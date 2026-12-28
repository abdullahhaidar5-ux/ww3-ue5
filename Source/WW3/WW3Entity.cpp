#include "WW3Entity.h"
#include "WW3.h"
#include "WW3GameMode.h"
#include "WW3FX.h"
#include "WW3CombatSubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3SpecDatabase.h"
#include "WW3MoraleSubsystem.h"
#include "WW3AudioSubsystem.h"
#include "WW3AISubsystem.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3MassBattleSubsystem.h"
#include "WW3CommandRouterSubsystem.h"
#include "WW3SpatialHashGrid.h"
#include "WW3ScaleTable.h"
#include "WW3FactionVisualRegistry.h"
#include "WW3VFXSubsystem.h"
#include "WW3VfxDirector.h"
#include "WW3InfantryVisualSubsystem.h"
#include "WW3CombatRules.h"
#include "WW3ProjectileActor.h"
#include "WW3CoverPropActor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/AudioComponent.h"
#include "Components/SceneComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "Animation/AnimSequence.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/PackageName.h"
#include "Misc/App.h"

namespace
{
    struct FWW3IncomingDangerZone
    {
        FVector Pos = FVector::ZeroVector;
        float RadiusUU = 800.f;
        float ExpireWorldTime = 0.f;
    };
    TArray<FWW3IncomingDangerZone> GIncomingDangerZones;

    struct FWW3ArtilleryShotRecord
    {
        int32 Team = 0;
        FVector Pos = FVector::ZeroVector;
        float WorldTime = 0.f;
    };
    TArray<FWW3ArtilleryShotRecord> GRecentArtilleryShots;

    struct FWW3SeaMineRecord
    {
        int32 Team = 0;
        FVector Pos = FVector::ZeroVector;
        float RadiusUU = 240.f;
        float PlacedTime = 0.f;
    };
    TArray<FWW3SeaMineRecord> GActiveSeaMines;

    TMap<FString, TWeakObjectPtr<UTexture2D>> GCachedEntityFlagTextures;

    static void RecordGlobalArtilleryShot(int32 TeamId, const FVector& ShotPos, float WorldTime)
    {
        // Prune stale or PIE-reset entries
        GRecentArtilleryShots.RemoveAll([WorldTime](const FWW3ArtilleryShotRecord& R)
        {
            return (WorldTime < R.WorldTime) || (WorldTime - R.WorldTime > 8.f);
        });
        if (GRecentArtilleryShots.Num() > 64) GRecentArtilleryShots.RemoveAt(0);
        GRecentArtilleryShots.Add({ TeamId, ShotPos, WorldTime });
    }

    static UTexture2D* LoadCachedEntityFlagTexture(const FString& NationCode)
    {
        const FString Code = NationCode.ToUpper().TrimStartAndEnd();
        if (Code.IsEmpty()) return nullptr;
        if (const TWeakObjectPtr<UTexture2D>* Found = GCachedEntityFlagTextures.Find(Code))
        {
            return Found->Get();
        }
        const FString TexPath = FWW3FactionVisualRegistry::ResolveFlagTexturePath(FName(*Code));
        if (TexPath.IsEmpty()) return nullptr;
        UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s.T_Flag_%s"), *TexPath, *Code), nullptr, LOAD_NoWarn | LOAD_Quiet);
        GCachedEntityFlagTextures.Add(Code, Tex);
        return Tex;
    }

    static EWW3InfantryRoleWeapon ResolveInfantryRoleWeapon(const FWW3EntityDef& InDef, bool bIsHero)
    {
        if (bIsHero) return EWW3InfantryRoleWeapon::OfficerSidearm;
        const FString KL = InDef.Key.ToString().ToLower();
        const FString CL = InDef.Cls.ToString().ToLower();
        if (KL == TEXT("at") || KL == TEXT("atk") || CL == TEXT("at") || KL.Contains(TEXT("rpg")) || KL.Contains(TEXT("atgm")))
        {
            return EWW3InfantryRoleWeapon::RPG;
        }
        if (KL == TEXT("sniper") || KL == TEXT("snipe") || KL == TEXT("recon") || CL == TEXT("snipe") || CL == TEXT("recon"))
        {
            return EWW3InfantryRoleWeapon::Sniper;
        }
        if (KL == TEXT("mortar") || CL == TEXT("mortar"))
        {
            return EWW3InfantryRoleWeapon::Mortar;
        }
        return EWW3InfantryRoleWeapon::Auto;
    }

    static uint8 ResolveCombatRulesArmorClass(const AWW3Entity* Ent)
    {
        if (!Ent) return 0;
        if (Ent->Def.Category == EWW3Category::Aircraft) return 3;
        if (Ent->Def.Category == EWW3Category::Infantry) return 0;
        if (Ent->Def.Armor == TEXT("heavy") || Ent->Def.Cls == TEXT("tank") || Ent->IsBuilding()) return 2;
        return 1;
    }

    static EWW3WeaponAudioClass ResolveEntityWeaponAudioClass(const FWW3EntityDef& Def, FName WepTypeOverride, FName FactionKey)
    {
        const FString W = WepTypeOverride.ToString().ToLower();
        const FString K = Def.Key.ToString().ToLower();
        const FString C = Def.Cls.ToString().ToLower();
        const FString N = Def.Name.ToLower();

        if (W == TEXT("arty") || W == TEXT("howitzer") || W == TEXT("artillery") || W == TEXT("spg") || W == TEXT("bomb") || W == TEXT("bb")
            || C == TEXT("arty") || C == TEXT("spg"))
        {
            return EWW3WeaponAudioClass::Artillery_Launch;
        }
        if (W == TEXT("mortar") || K.Contains(TEXT("mortar")) || C == TEXT("mortar"))
        {
            return EWW3WeaponAudioClass::Mortar_Launch;
        }
        if (W == TEXT("rocket") || W == TEXT("rpg") || W == TEXT("atgm") || W == TEXT("at") || W == TEXT("missile") || W == TEXT("sam") || W == TEXT("mlrs")
            || K.Contains(TEXT("rpg")) || K.Contains(TEXT("atgm")) || K.Contains(TEXT("javelin")) || C == TEXT("at") || C == TEXT("mlrs"))
        {
            return EWW3WeaponAudioClass::RPG_ATGM_Launch;
        }
        if (W == TEXT("tank") || W == TEXT("cannon") || W == TEXT("shell") || W == TEXT("ap"))
        {
            return EWW3WeaponAudioClass::TankCannon;
        }
        if (W == TEXT("auto") || W == TEXT("autocannon") || W == TEXT("aa") || W == TEXT("ifv") || C == TEXT("ifv"))
        {
            return EWW3WeaponAudioClass::Autocannon;
        }
        if (W == TEXT("sniper") || W == TEXT("dmr") || W == TEXT("bolt")
            || K.Contains(TEXT("sniper")) || C.Contains(TEXT("sniper")) || N.Contains(TEXT("sniper")))
        {
            return EWW3WeaponAudioClass::Sniper;
        }
        if (W == TEXT("mg") || W == TEXT("hmg") || W == TEXT("lmg") || W == TEXT("saw") || W == TEXT("gpmg")
            || K == TEXT("mg") || K == TEXT("hmg") || K == TEXT("lmg") || C == TEXT("mg") || C == TEXT("hmg")
            || N.Contains(TEXT("machine gun")) || N.Contains(TEXT("mg ")) || N.Contains(TEXT("hmg")))
        {
            return EWW3WeaponAudioClass::MG;
        }
        if (W == TEXT("gun"))
        {
            if (Def.Category == EWW3Category::Infantry)
            {
                return (UWW3AudioSubsystem::MapFactionKeyToBarkFaction(FactionKey) == EWW3BarkFaction::OPFOR)
                    ? EWW3WeaponAudioClass::Rifle_OPFOR
                    : EWW3WeaponAudioClass::Rifle_US;
            }
            return EWW3WeaponAudioClass::Autocannon;
        }
        return UWW3AudioSubsystem::MapWeaponNameToAudioClass(WepTypeOverride, FactionKey);
    }

    static EWW3ImpactSurface ResolveImpactSurfaceForEntity(const AWW3Entity* Victim)
    {
        if (!Victim) return EWW3ImpactSurface::Dirt;
        if (Victim->IsBuilding()) return EWW3ImpactSurface::Concrete;
        if (Victim->Def.Category == EWW3Category::Vehicle
            || Victim->Def.Category == EWW3Category::Naval
            || Victim->Def.Category == EWW3Category::Aircraft)
        {
            return EWW3ImpactSurface::Metal;
        }
        return EWW3ImpactSurface::Dirt;
    }

    static EWW3ExplosionSize ResolveExplosionSize(float SplashSim)
    {
        if (SplashSim >= 45.f) return EWW3ExplosionSize::Large;
        if (SplashSim >= 24.f) return EWW3ExplosionSize::Medium;
        return EWW3ExplosionSize::Small;
    }

    /** Fast O(1) bilinear height + finite-difference terrain normal using cached NavGrid (zero physics raycasts). */
    bool SampleTerrainHeightAndSlopeFast(
        const UWW3PathfindingSubsystem* PathSys,
        float X, float Y,
        float& OutZ,
        FVector& OutNormal,
        bool bIncludeBridge = true)
    {
        if (!PathSys || !PathSys->IsGridBuilt())
        {
            return false;
        }
        constexpr float StepUU = 85.f;
        const float ZC = PathSys->SampleTerrainHeightZ(FVector(X, Y, 0.f), bIncludeBridge);
        const float ZPosX = PathSys->SampleTerrainHeightZ(FVector(X + StepUU, Y, 0.f), bIncludeBridge);
        const float ZNegX = PathSys->SampleTerrainHeightZ(FVector(X - StepUU, Y, 0.f), bIncludeBridge);
        const float ZPosY = PathSys->SampleTerrainHeightZ(FVector(X, Y + StepUU, 0.f), bIncludeBridge);
        const float ZNegY = PathSys->SampleTerrainHeightZ(FVector(X, Y - StepUU, 0.f), bIncludeBridge);

        const float DzDx = (ZPosX - ZNegX) / (2.f * StepUU);
        const float DzDy = (ZPosY - ZNegY) / (2.f * StepUU);
        OutZ = ZC;
        OutNormal = FVector(-DzDx, -DzDy, 1.f).GetSafeNormal();
        return true;
    }

    struct FSoldierPoseSet
    {
        TWeakObjectPtr<UStaticMesh> IdleMesh;
        TWeakObjectPtr<UStaticMesh> RunMeshes[6];
        TWeakObjectPtr<UStaticMesh> CrouchMesh;
        float IdleMinZ = 0.f;
        float CrouchMinZ = 0.f;
        bool bHasArticulatedIdle = false;
        bool bHasArticulatedRun = false;
        bool bHasArticulatedCrouch = false;
        bool bResolved = false;
    };

    struct FSoldierPoseCache
    {
        TWeakObjectPtr<AWW3GameMode> CachedGM;
        TMap<FName, FSoldierPoseSet> Sets;

        static UStaticMesh* ProbeSoldierPoseMesh(AWW3GameMode* GM, const FString& ArchName, const FString& PoseName)
        {
            if (!GM) return nullptr;
            const FString BaseAsset = ArchName + TEXT("_") + PoseName;
            const FString Candidates[] = {
                FString::Printf(TEXT("/Game/Assets/Soldiers/%s/StaticMeshes/%s"), *ArchName, *BaseAsset),
                FString::Printf(TEXT("/Game/Assets/Soldiers/%s/%s/StaticMeshes/%s"), *BaseAsset, *BaseAsset, *BaseAsset),
                FString::Printf(TEXT("/Game/Assets/Soldiers/%s/StaticMeshes/%s"), *BaseAsset, *BaseAsset),
                FString::Printf(TEXT("/Game/Assets/Soldiers/%s/%s/StaticMeshes/%s"), *ArchName, *BaseAsset, *BaseAsset),
                FString::Printf(TEXT("/Game/Assets/Soldiers/%s"), *BaseAsset),
                FString::Printf(TEXT("/Game/Assets/Soldiers/%s/%s"), *ArchName, *BaseAsset),
                FString::Printf(TEXT("/Game/Assets/Soldiers/StaticMeshes/%s"), *BaseAsset)
            };
            for (const FString& PkgPath : Candidates)
            {
                if (UStaticMesh* M = GM->ResolveMesh(PkgPath, NAME_None))
                {
                    return M;
                }
            }
            return nullptr;
        }

        const FSoldierPoseSet* GetOrResolve(AWW3GameMode* GM, FName ArchKey, const FString& FallbackPath)
        {
            if (!GM || ArchKey.IsNone()) return nullptr;
            if (CachedGM.Get() != GM)
            {
                Sets.Reset();
                CachedGM = GM;
            }
            if (const FSoldierPoseSet* Existing = Sets.Find(ArchKey))
            {
                if (Existing->bResolved)
                {
                    return Existing;
                }
            }

            FSoldierPoseSet& Set = Sets.FindOrAdd(ArchKey);
            const FString ArchName = ArchKey.ToString();

            UStaticMesh* LoadedIdle = ProbeSoldierPoseMesh(GM, ArchName, TEXT("idle"));
            UStaticMesh* FallbackMesh = nullptr;
            if (!LoadedIdle)
            {
                if (!FallbackPath.IsEmpty())
                {
                    FallbackMesh = GM->ResolveMesh(FallbackPath, NAME_None);
                }
                if (!FallbackMesh)
                {
                    FallbackMesh = GM->ResolveMesh(TEXT("/Game/Assets/Infantry/SM_WW3_Inf_Rifleman"), NAME_None);
                }
            }

            UStaticMesh* EffectiveIdle = LoadedIdle ? LoadedIdle : FallbackMesh;
            Set.IdleMesh = EffectiveIdle;
            Set.bHasArticulatedIdle = (LoadedIdle != nullptr);
            if (EffectiveIdle)
            {
                Set.IdleMinZ = static_cast<float>(EffectiveIdle->GetBounds().GetBox().Min.Z);
            }

            UStaticMesh* LoadedCrouch = ProbeSoldierPoseMesh(GM, ArchName, TEXT("crouch"));
            Set.bHasArticulatedCrouch = (LoadedCrouch != nullptr);
            UStaticMesh* EffectiveCrouch = LoadedCrouch ? LoadedCrouch : EffectiveIdle;
            Set.CrouchMesh = EffectiveCrouch;
            if (EffectiveCrouch)
            {
                Set.CrouchMinZ = static_cast<float>(EffectiveCrouch->GetBounds().GetBox().Min.Z);
            }

            UStaticMesh* FirstValidRun = nullptr;
            int32 ValidRunCount = 0;
            for (int32 r = 0; r < 6; ++r)
            {
                if (UStaticMesh* RM = ProbeSoldierPoseMesh(GM, ArchName, FString::Printf(TEXT("run%d"), r)))
                {
                    Set.RunMeshes[r] = RM;
                    if (!FirstValidRun) FirstValidRun = RM;
                    ++ValidRunCount;
                }
            }
            Set.bHasArticulatedRun = (ValidRunCount > 0);
            for (int32 r = 0; r < 6; ++r)
            {
                if (!Set.RunMeshes[r].IsValid())
                {
                    Set.RunMeshes[r] = FirstValidRun ? FirstValidRun : EffectiveIdle;
                }
            }

            Set.bResolved = true;
            return &Set;
        }
    };

    static FSoldierPoseCache GSoldierPoseCache;

    bool IsWave5RoleSilhouetteMesh(const UStaticMesh* Mesh)
    {
        if (!Mesh) return false;
        const FString PathName = Mesh->GetPathName();
        const FString Name = Mesh->GetName();
        return PathName.Contains(TEXT("/Assets/Infantry/SM_WW3_Inf_"))
            || PathName.Contains(TEXT("/Assets/Cycle10/SM_WW3_Inf_"))
            || Name.StartsWith(TEXT("SM_WW3_Inf_"))
            || PathName.Contains(TEXT("/Assets/Cycle1/SM_WW3_Leader_"))
            || PathName.Contains(TEXT("/Assets/Cycle9/SM_WW3_Leader_"))
            || PathName.Contains(TEXT("/Assets/Leaders/SM_WW3_Leader_"))
            || Name.StartsWith(TEXT("SM_WW3_Leader_"));
    }

    bool IsRealHumanOrLeaderMesh(const UStaticMesh* Mesh, FName SoldierArchKey)
    {
        if (!SoldierArchKey.IsNone()) return true;
        if (!Mesh) return false;
        if (IsWave5RoleSilhouetteMesh(Mesh)) return true;
        const FString Low = Mesh->GetPathName().ToLower();
        return Low.Contains(TEXT("sol_w")) || Low.Contains(TEXT("sol_e")) || Low.Contains(TEXT("sol_m"));
    }

    /** Cycle 11: Resolve & weakly cache bloc-authentic 2K infantry uniform camo materials (zero overhead in headless soak). */
    UMaterialInterface* ResolveBlocInfantryUniformCamo(EWW3VisualBloc Bloc)
    {
        if (!FApp::CanEverRender() || Bloc == EWW3VisualBloc::WesternNATO)
        {
            return nullptr; // WesternNATO keeps default MI_C10_Inf_Modern_Multicam
        }

        int32 CacheIdx = INDEX_NONE;
        const TCHAR* MatPkgPath = nullptr;
        switch (Bloc)
        {
        case EWW3VisualBloc::EasternEurasian:
            CacheIdx = 0;
            MatPkgPath = TEXT("/Game/Materials/Cycle9_2K/MI_C9_Leader_East_EMR_Digiflora");
            break;
        case EWW3VisualBloc::AxisResistance:
            CacheIdx = 1;
            MatPkgPath = TEXT("/Game/Materials/Cycle9_2K/MI_C9_Leader_Axis_Desert_Officer");
            break;
        case EWW3VisualBloc::IndoPacific:
            CacheIdx = 2;
            MatPkgPath = TEXT("/Game/Materials/Cycle9_2K/MI_C9_Leader_Pac_Type21_Camo");
            break;
        default:
            return nullptr;
        }

        static TWeakObjectPtr<UMaterialInterface> GCachedBlocCamoMats[3];
        static bool bMissingBlocCamoMat[3] = { false, false, false };

        if (UMaterialInterface* Cached = GCachedBlocCamoMats[CacheIdx].Get())
        {
            return Cached;
        }
        if (bMissingBlocCamoMat[CacheIdx])
        {
            return nullptr;
        }

        const FString PkgStr(MatPkgPath);
        if (!FPackageName::IsValidLongPackageName(PkgStr) || !FPackageName::DoesPackageExist(PkgStr))
        {
            bMissingBlocCamoMat[CacheIdx] = true;
            return nullptr;
        }

        const FString ShortName = FPackageName::GetShortName(PkgStr);
        UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(
            nullptr, *(PkgStr + TEXT(".") + ShortName), nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!Loaded)
        {
            Loaded = LoadObject<UMaterialInterface>(nullptr, *PkgStr, nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        if (Loaded)
        {
            GCachedBlocCamoMats[CacheIdx] = Loaded;
            return Loaded;
        }
        bMissingBlocCamoMat[CacheIdx] = true;
        return nullptr;
    }

    UMaterialInterface* GetCachedJetAfterburnerMaterial(AWW3GameMode* GM)
    {
        static TWeakObjectPtr<UMaterialInterface> GCachedAfterburnerMat;
        static bool bAttemptedAfterburnerMatLoad = false;
        if (!GCachedAfterburnerMat.IsValid() && !bAttemptedAfterburnerMatLoad)
        {
            bAttemptedAfterburnerMatLoad = true;
            const FString MatPkg(TEXT("/Game/Materials/M_WW3_RocketExhaust"));
            if (FPackageName::DoesPackageExist(MatPkg))
            {
                GCachedAfterburnerMat = LoadObject<UMaterialInterface>(
                    nullptr,
                    TEXT("/Game/Materials/M_WW3_RocketExhaust.M_WW3_RocketExhaust"),
                    nullptr,
                    LOAD_NoWarn | LOAD_Quiet);
            }
        }
        if (UMaterialInterface* M = GCachedAfterburnerMat.Get())
        {
            return M;
        }
        if (GM)
        {
            if (UMaterialInterface* TracerM = GM->GetTracerMaterial()) return TracerM;
            return GM->GetFXMaterial();
        }
        return nullptr;
    }
}

bool AWW3Entity::IsDroneAircraft() const
{
    return CachedAirKind == 3;
}

bool AWW3Entity::IsHeliAircraft() const
{
    return CachedAirKind == 2;
}

bool AWW3Entity::IsJetAircraft() const
{
    return CachedAirKind == 1;
}

bool AWW3Entity::IsSuicideDrone() const
{
    if (!IsDroneAircraft())
    {
        return false;
    }
    if (Def.Key == TEXT("uav")
        || Def.Key == TEXT("tb2")
        || Def.Name.Contains(TEXT("Reaper"))
        || Def.Name.Contains(TEXT("Orion"))
        || Def.Name.Contains(TEXT("TB2"))
        || Def.Name.Contains(TEXT("Gaza")))
    {
        return false;
    }
    return (Def.Weapon.Type == TEXT("boom")
        || Def.Key == TEXT("drone")
        || Def.Name.Contains(TEXT("Shahed-136"))
        || Def.Name.Contains(TEXT("Geran"))
        || Def.Name.Contains(TEXT("Al-Hadeer"))
        || Def.Name.Contains(TEXT("FPV")));
}

bool AWW3Entity::IsFPVDrone() const
{
    if (!IsDroneAircraft())
    {
        return false;
    }
    const FString KeyL = Def.Key.ToString().ToLower();
    const FString NameL = Def.Name.ToLower();
    const FString MeshL = Def.MeshKey.ToLower();
    return (KeyL == TEXT("drone") && (FactionKey == TEXT("UA") || NameL.Contains(TEXT("fpv"))))
        || KeyL == TEXT("fpvt")
        || KeyL.Contains(TEXT("fpv"))
        || KeyL.Contains(TEXT("quad"))
        || NameL.Contains(TEXT("fpv"))
        || NameL.Contains(TEXT("quad"))
        || MeshL.Contains(TEXT("fpv"))
        || MeshL.Contains(TEXT("quad"));
}

void AWW3Entity::BeginCarrierLaunchLiftOff(float StartWorldZ)
{
    DroneDiveAltitudeOffset = StartWorldZ - BaseZ;
    FVector Loc = GetActorLocation();
    Loc.Z = StartWorldZ;
    SetActorLocation(Loc);
    AircraftPitchDeg = 18.f;
}

AWW3Entity::AWW3Entity()
{
    PrimaryActorTick.bCanEverTick = true;

    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    ModelPivot = CreateDefaultSubobject<USceneComponent>(TEXT("ModelPivot"));
    ModelPivot->SetupAttachment(Root);

    Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
    Body->SetupAttachment(ModelPivot);
    Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Body->SetCollisionObjectType(ECC_WorldDynamic);
    Body->SetCollisionResponseToAllChannels(ECR_Ignore);
    Body->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Body->SetGenerateOverlapEvents(false);
    Body->CastShadow = true;
    Body->SetCanEverAffectNavigation(false);
    Body->SetReceivesDecals(false);

    TurretPivot = CreateDefaultSubobject<USceneComponent>(TEXT("TurretPivot"));
    TurretPivot->SetupAttachment(ModelPivot);

    TurretMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TurretMesh"));
    TurretMesh->SetupAttachment(TurretPivot);
    TurretMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    TurretMesh->SetGenerateOverlapEvents(false);
    TurretMesh->CastShadow = true;
    TurretMesh->SetCanEverAffectNavigation(false);
    TurretMesh->SetReceivesDecals(false);
    TurretMesh->SetVisibility(false);

    GunPivot = CreateDefaultSubobject<USceneComponent>(TEXT("GunPivot"));
    GunPivot->SetupAttachment(TurretPivot);

    GunMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GunMesh"));
    GunMesh->SetupAttachment(GunPivot);
    GunMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GunMesh->SetGenerateOverlapEvents(false);
    GunMesh->CastShadow = true;
    GunMesh->SetCanEverAffectNavigation(false);
    GunMesh->SetReceivesDecals(false);
    GunMesh->SetVisibility(false);

    TrackMeshL = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TrackMeshL"));
    TrackMeshL->SetupAttachment(ModelPivot);
    TrackMeshL->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    TrackMeshL->SetGenerateOverlapEvents(false);
    TrackMeshL->CastShadow = true;
    TrackMeshL->SetCanEverAffectNavigation(false);
    TrackMeshL->SetReceivesDecals(false);
    TrackMeshL->SetVisibility(false);

    TrackMeshR = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TrackMeshR"));
    TrackMeshR->SetupAttachment(ModelPivot);
    TrackMeshR->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    TrackMeshR->SetGenerateOverlapEvents(false);
    TrackMeshR->CastShadow = true;
    TrackMeshR->SetCanEverAffectNavigation(false);
    TrackMeshR->SetReceivesDecals(false);
    TrackMeshR->SetVisibility(false);

    SelectRing = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SelectRing"));
    SelectRing->SetupAttachment(Root);
    SelectRing->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SelectRing->SetGenerateOverlapEvents(false);
    SelectRing->CastShadow = false;
    SelectRing->SetCanEverAffectNavigation(false);
    SelectRing->SetReceivesDecals(false);

    CoverRing = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CoverRing"));
    CoverRing->SetupAttachment(Root);
    CoverRing->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CoverRing->SetGenerateOverlapEvents(false);
    CoverRing->CastShadow = false;
    CoverRing->SetCanEverAffectNavigation(false);
    CoverRing->SetReceivesDecals(false);

    Tags.Add(TEXT("WW3_Entity"));
}

void AWW3Entity::InitEntity(AWW3GameMode* InGM, int32 InTeam, const FWW3FactionDef& Faction, const FWW3EntityDef& InDef, bool bStartConstructed)
{
    GM = InGM;
    Team = InTeam;
    FactionKey = Faction.Key;
    Def = InDef;

    // Cache aircraft subtype once at init (eliminates per-tick FString::ToLower() heap allocations!)
    CachedAirKind = 0;
    MoveOrderGroupId = 0;
    PathNavGen = 0;
    bLastAvoidThreat = false;
    bReverseGearActive = false;
    LastPursuitTargetPos = FVector::ZeroVector;
    bHasLastPursuitTargetPos = false;
    bRegisteredNavObstacle = false;
    RegisteredObstacleCenter = FVector::ZeroVector;
    RegisteredObstacleExtents = FVector::ZeroVector;
    RegisteredObstacleYaw = 0.f;
    BuildingObstacleHalfExtents = FVector::ZeroVector;
    ResetPathProgressTracking();
    bIsLoiteringMunition = false;
    bKamikazeDiving = false;
    bKamikazeDiveSoundPlayed = false;
    JetBreakawayTimer = 0.f;
    JetOrbitTurnSign = ((GetUniqueID() & 1u) == 0u) ? 1.f : -1.f;
    StopDroneBuzzAudio();
    if (Def.Category == EWW3Category::Aircraft)
    {
        const FString KeyLower = Def.Key.ToString().ToLower();
        const FString MeshLower = Def.MeshKey.ToLower();
        const bool bDrone = (Def.Cls == TEXT("drone")
            || KeyLower == TEXT("tb2") || KeyLower == TEXT("fpvt") || KeyLower.Contains(TEXT("fpv")) || KeyLower.Contains(TEXT("quad"))
            || KeyLower.Contains(TEXT("drone")) || KeyLower.Contains(TEXT("uav")) || KeyLower.Contains(TEXT("shahed")) || KeyLower.Contains(TEXT("loiter"))
            || MeshLower.Contains(TEXT("drone")) || MeshLower.Contains(TEXT("shahed")) || MeshLower.Contains(TEXT("reaper")) || MeshLower.Contains(TEXT("tb2")) || MeshLower.Contains(TEXT("uav")) || MeshLower.Contains(TEXT("fpv")));
        // Classify fixed-wing AC-130 gunships (14 nations) and C-17 strategic airlifters (5 nations) BEFORE the heli class check!
        const bool bFixedWingOverride = (KeyLower == TEXT("ac130") || KeyLower == TEXT("c17"));
        if (bDrone)
        {
            CachedAirKind = 3;
            bIsLoiteringMunition = IsSuicideDrone();
        }
        else if (bFixedWingOverride)
        {
            CachedAirKind = 1;
        }
        else
        {
            const bool bHeli = (Def.Cls == TEXT("heli") || KeyLower == TEXT("heli") || KeyLower == TEXT("airlift") || KeyLower == TEXT("heavylift")
                || MeshLower.Contains(TEXT("heli")) || MeshLower.Contains(TEXT("apache"))
                || MeshLower.Contains(TEXT("uh60")) || MeshLower.Contains(TEXT("mi8"))
                || MeshLower.Contains(TEXT("mi24")) || MeshLower.Contains(TEXT("mi28"))
                || MeshLower.Contains(TEXT("ka52")) || MeshLower.Contains(TEXT("ah1"))
                || MeshLower.Contains(TEXT("chinook")) || MeshLower.Contains(TEXT("mi26")));
            CachedAirKind = bHeli ? 2 : 1;
        }
    }

    const FWW3TeamState* TeamSt = GM ? GM->GetTeamConst(Team) : nullptr;
    const float UpgHP = TeamSt ? TeamSt->UpgradeHPMult : 1.f;
    float ModHPMult = 1.f;
    if (TeamSt)
    {
        if (Def.Category == EWW3Category::Infantry)      ModHPMult = TeamSt->ActiveMods.InfantryHPMult;
        else if (Def.Category == EWW3Category::Vehicle)
        {
            ModHPMult = TeamSt->ActiveMods.VehicleHPMult;
            if (Def.Cls == TEXT("tank") || Def.Cls == TEXT("apc") || Def.Cls == TEXT("ifv")
                || Def.Key == TEXT("overlord") || Def.Key == TEXT("super_tank"))
            {
                ModHPMult *= FMath::Max(0.5f, TeamSt->ActiveMods.TankApcHPMult);
            }
        }
        else if (Def.Category == EWW3Category::Building) ModHPMult = TeamSt->ActiveMods.BuildingHPMult;
    }
    MaxHealth = FMath::Max(1.f, Def.HP * Faction.HPMod * UpgHP * FMath::Max(0.25f, ModHPMult));
    Health = MaxHealth;
    Morale = 100.f;
    Suppression = 0.f;
    CurrentCover = EWW3CoverLevel::None;
    CoverState = EWW3CombatCoverState::Exposed;
    bInGarrison = false;
    GarrisonedBuilding.Reset();
    PendingGarrisonTarget.Reset();
    VehicleCritsMask = 0;
    DriverStunTimer = 0.f;
    CritRepairAccumSec = 0.f;
    DeflectedTextCooldown = 0.f;
    TankSpottedBarkCooldown = 0.f;
    bHasCoverSnapSlots = false;
    bEngineLoopAttached = false;
    for (int32 s = 0; s < 4; ++s)
    {
        DefaultSquadOffsets[s] = FVector::ZeroVector;
        CoverSnapLocalOffsets[s] = FVector::ZeroVector;
    }
    KillCount = 0;
    VetRank = 0;
    UnitXP = 0.f;
    InfantryKit = EWW3InfantryKit::None;
    SmokeCharges = WW3CombatRules::SmokeMaxCharges;
    bPlayerRetreating = false;
    bGuardOrder = false;
    GuardAnchor = FVector::ZeroVector;
    GuardFollowTarget.Reset();
    bForceFireGround = false;
    ForceFireLocation = FVector::ZeroVector;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    RepairBuildingTarget.Reset();
    bEngagingMassTarget = false;
    bAbandoned = false;
    ReCrewProgress = 0.f;
    ReCrewTeam = -1;
    AbandonGraceTimer = 0.f;
    LastMoveTimeSec = -99.f;
    HarvTimer = 0.f;
    HarvFieldLoc = FVector::ZeroVector;
    HarvDepot.Reset();
    LastAliveMembers = Def.IsSingleModelInfantry() ? 1 : 4;

    if (!IsBuilding() && ((!Def.bNoAttack && Def.Weapon.Damage > 0.f) || Def.Cls == TEXT("ammot")))
    {
        const FName BlocCode = WW3BlocMask::IndexToKey(static_cast<uint8>(Faction.Bloc));
        MaxAmmo = static_cast<float>(WW3CombatRules::GetClassAmmoCap(
            Def.Cls, Def.Weapon.Type, Def.Weapon.CooldownSec, BlocCode, Def.MaxAmmo));
    }
    else
    {
        MaxAmmo = 0.f;
    }
    Ammo = MaxAmmo;

    bConstructed = bStartConstructed || !IsBuilding();
    BuildProgress = bConstructed ? 1.f : 0.02f;
    if (IsBuilding() && !bConstructed) Health = MaxHealth * 0.1f;

    Tags.Add(IsBuilding() ? FName(TEXT("WW3_Building")) : FName(TEXT("WW3_Unit")));
    BuildVisuals(Faction);

    // Initialize hyper-realistic vehicle/unit physics parameters
    VehiclePhys = UWW3PhysicsSubsystem::GetVehiclePhysicsParams(Def.Cls, Def.Armor, VisualRadius);
    if (Def.Category == EWW3Category::Infantry) VehiclePhys.MassTons = 0.45f;
    else if (Def.Category == EWW3Category::Building) VehiclePhys.MassTons = 5000.f;
    else if (Def.Category == EWW3Category::Naval) VehiclePhys.MassTons = Def.bAircraftCarrier ? 4500.f : 1200.f;

    BaseZ = GetActorLocation().Z;
    Suspension.GroundZ = BaseZ;
    Suspension.RoughnessPhase = FMath::FRandRange(0.f, 62.83f);
    LastYawDeg = static_cast<float>(GetActorRotation().Yaw);
    StuckCheckPos = GetActorLocation();
    PrevActorLoc = GetActorLocation();
    bHasPrevActorLoc = true;
    LastTrackMarkPos = GetActorLocation();
    bHasLastTrackMarkPos = true;
    EngineThrottle = 0.f;
    HeliLastFwdSpeed = 0.f;
    HeliLastRightSpeed = 0.f;
    HeliRotorRPM = 0.15f;
    bHeliCrashing = false;
    HeliCrashTimer = 0.f;
    HeliCrashSmokeAccum = 0.f;
    HeliCrashVel = FVector::ZeroVector;
    JetFlybyCooldown = 0.f;
    JetVaporPuffAccum = 0.f;
    SiloLaunchTimer = 0.f;
    SiloDoorOpenAlpha = 0.f;
    SiloDoorOpenTarget = 0.f;
    SiloSteamAccum = 0.f;
    SiloWarningPhase = 0.f;
    LeaderCommandGestureTimer = 0.f;
    LastObservedLeaderCooldown = 0.f;
    for (int32 m = 0; m < 4; ++m)
    {
        InfantryMemberShotCount[m] = 0;
        bMemberDead[m] = false;
        LastMemberHitDir[m] = FVector::ZeroVector;
    }
    TargetReevalTimer = 0.6f;
    AutoCoverSeekCooldown = 0.f;
    StandoffKiteCooldown = 0.f;
    SupportAuraTimer = FMath::FRandRange(0.1f, 0.5f);
    DroneCarrierWaveCooldown = 2.0f;
    FPVLaunchCooldown = 0.f;
    GrenadeThrowCooldown = FMath::FRandRange(2.0f, 5.0f);
    DecoyFireTimer = FMath::FRandRange(1.5f, 3.5f);
    HackerStunCooldown = 4.0f;
    MineDropTimer = FMath::FRandRange(3.0f, 6.0f);
    SonarPulseTimer = FMath::FRandRange(0.2f, 0.6f);
    SubCurrentDepthZ = -135.f;
    EWJammedTimer = 0.f;
    SpottedAccuracyBuffTimer = 0.f;
    CommissarAuraTimer = 0.f;
    OfficerAuraTimer = 0.f;
    RaidLeadAuraTimer = 0.f;
    EWEmpAutoCooldown = 0.f;
    LastDamageSourceTimer = 0.f;
    LastDamageSourceDir = FVector::ZeroVector;
    LastAttackerEntity.Reset();
    bWoundedAutoWithdrew = false;
    bHasTandemRotors = false;
    bIsUsingWave7FlagMesh = false;
    TandemRearRotorPivot = nullptr;
    SmoothedInfantryVel2D = FVector2D::ZeroVector;
    InfantryFootstepTimer = FMath::FRandRange(0.15f, 0.45f);
    bHasPendingCoverSprint = false;
    PendingCoverAnchor = FVector::ZeroVector;
    PendingCoverFaceYaw = 0.f;
    LastNeutralTurnNorm = 0.f;
    WheeledKTurnTimer = 0.f;
    WheeledKTurnSign = 1.f;
    TransientTurretTarget.Reset();
    TransientTurretHoldTimer = 0.f;
    LastTurretHullYawDeg = LastYawDeg;
    bHasLastTurretHullYaw = true;
    CurrentTurretVelDegSec = 0.f;
    TurretAudioVol = 0.001f;
    RotorWashTimer = FMath::FRandRange(0.15f, 0.45f);
    RotorWashAngle = FMath::FRandRange(0.f, 6.283185f);
    ApsCooldownTimer = 0.f;
    EwPulseTimer = FMath::FRandRange(0.8f, 3.2f);

    // Realistic per-class turret traverse rate & hydraulic traverse audio loop
    if (bHasIndependentTurret && !IsBuilding() && Def.Category == EWW3Category::Vehicle)
    {
        if (bIsHeavySPGHowitzer || Def.Cls == TEXT("arty") || Def.Key == TEXT("arty"))
        {
            TurretTurnRateDegSec = 52.f;
        }
        else if (Def.Cls == TEXT("tank") || Def.Key == TEXT("tank") || Def.Key == TEXT("mbt") || Def.Armor == TEXT("heavy"))
        {
            TurretTurnRateDegSec = 85.f;
        }
        else
        {
            TurretTurnRateDegSec = 145.f;
        }
        if (FApp::CanEverRender())
        {
            if (UWorld* AudW = GetWorld())
            {
                if (UWW3AudioSubsystem* Aud = AudW->GetSubsystem<UWW3AudioSubsystem>())
                {
                    TurretTraverseAudioComp = Aud->SpawnTurretTraverseLoop(RootComponent);
                    if (TurretTraverseAudioComp)
                    {
                        TurretTraverseAudioComp->SetVolumeMultiplier(0.001f);
                    }
                }
            }
        }
    }

    if (Def.Category == EWW3Category::Aircraft)
    {
        // Realistic RTS tactical altitudes (eliminates camera perspective magnification of drones & keeps jets visible in mid-zoom combat!)
        const FString AirKeyL = Def.Key.ToString().ToLower();
        if (IsFPVDrone())
        {
            BaseZ = 200.f;
        }
        else if (IsSuicideDrone())
        {
            BaseZ = 310.f;
        }
        else if (IsDroneAircraft())
        {
            BaseZ = 430.f;
        }
        else if (IsHeliAircraft())
        {
            HeliCruiseAGL = (AirKeyL == TEXT("airlift") || AirKeyL == TEXT("heavylift")) ? 620.f : 650.f;
            float InitTerrainZ = 0.f;
            if (UWorld* HeliW = GetWorld())
            {
                if (UWW3PathfindingSubsystem* PathSys = HeliW->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
                {
                    InitTerrainZ = PathSys->SampleTerrainHeightZ(GetActorLocation(), true);
                }
            }
            BaseZ = InitTerrainZ + HeliCruiseAGL;
        }
        else
        {
            BaseZ = (AirKeyL == TEXT("ac130")) ? 950.f : ((AirKeyL == TEXT("c17")) ? 1080.f : 1320.f);
        }
        SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, BaseZ));
        DroneOrbitCenter = FVector2D(GetActorLocation().X, GetActorLocation().Y);
        bHasDroneOrbitCenter = true;
        DroneDiveAltitudeOffset = 0.f;
        if (IsSuicideDrone())
        {
            if (UWorld* AudW = GetWorld())
            {
                if (UWW3AudioSubsystem* Aud = AudW->GetSubsystem<UWW3AudioSubsystem>())
                {
                    DroneBuzzAudioComp = Aud->SpawnDroneBuzzLoop(RootComponent, IsFPVDrone());
                }
            }
        }
        else if (IsJetAircraft() && FApp::CanEverRender())
        {
            if (UWorld* AudW = GetWorld())
            {
                if (UWW3AudioSubsystem* Aud = AudW->GetSubsystem<UWW3AudioSubsystem>())
                {
                    JetEngineAudioComp = Aud->SpawnJetEngineLoop(RootComponent);
                }
            }
        }
    }
    else if (Def.Category == EWW3Category::Naval)
    {
        // Lock naval vessels cleanly to the sea surface (never raycast down to seabed!)
        BaseZ = -65.f;
        SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, BaseZ));
    }

    // Register solid buildings on the dynamic Navigation Grid as oriented OBB footprints so units route cleanly around walls & corners!
    if (IsBuilding())
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>())
            {
                const FVector ObstacleCenter = GetActorLocation();
                const float ObstacleYawDeg = static_cast<float>(GetActorRotation().Yaw);
                FVector HalfExtents = BuildingObstacleHalfExtents;
                if (static_cast<float>(HalfExtents.X) < 10.f || static_cast<float>(HalfExtents.Y) < 10.f)
                {
                    const float FallbackHalf = FMath::Clamp(VisualRadius * 0.88f, 120.f, 1800.f);
                    HalfExtents = FVector(FallbackHalf, FallbackHalf, FMath::Clamp(VisualHeight * 0.5f, 120.f, 1200.f));
                }
                PathSys->SetBuildingObstacleOBB(ObstacleCenter, HalfExtents, ObstacleYawDeg, true);
                RegisteredObstacleCenter = ObstacleCenter;
                RegisteredObstacleExtents = HalfExtents;
                RegisteredObstacleYaw = ObstacleYawDeg;
                bRegisteredNavObstacle = true;
            }
        }
    }
    if (!bConstructed)
    {
        ModelPivot->SetRelativeScale3D(FVector(1.f, 1.f, 0.14f));
    }
    UWorld* InitWorld = GetWorld();
    ScanTimer = AWW3GameMode::SimRand01(InitWorld) * 0.3f;
    CoverTimer = AWW3GameMode::SimRand01(InitWorld) * 0.25f;
    SmokeTimer = FMath::FRandRange(0.4f, 1.1f);
    DustTimer = FMath::FRandRange(0.15f, 0.45f);
    ExhaustTimer = FMath::FRandRange(0.35f, 0.95f);
    GroundTraceTimer = AWW3GameMode::SimRandRange(InitWorld, 0.05f, 0.25f);
    AnimPhase = FMath::FRandRange(0.f, 6.28f);
    NeighborsScratch.Reserve(16);
    NeighborMetaScratch.Reserve(16);
}

void AWW3Entity::BuildVisuals(const FWW3FactionDef& Faction)
{
    // 1. Belt-and-suspenders duplicate mesh fix: prefer Def.MeshKey when valid; deduplicate SubMeshKeys via TSet<FString> & TSet<UStaticMesh*>
    if (ModelPivot)
    {
        ModelPivot->SetRelativeScale3D(FVector::OneVector);
    }
    bHasIndependentTurret = false;
    bSpinningRadarTurret = false;
    TurretYawDeg = 0.f;
    if (TurretMesh) TurretMesh->SetVisibility(false);
    if (GunMesh) GunMesh->SetVisibility(false);
    if (TrackMeshL) TrackMeshL->SetVisibility(false);
    if (TrackMeshR) TrackMeshR->SetVisibility(false);
    if (SiloDoorLComp) { SiloDoorLComp->DestroyComponent(); SiloDoorLComp = nullptr; }
    if (SiloDoorRComp) { SiloDoorRComp->DestroyComponent(); SiloDoorRComp = nullptr; }
    if (SiloWarningLight) { SiloWarningLight->DestroyComponent(); SiloWarningLight = nullptr; }
    for (UStaticMeshComponent* WC : WheelComps)
    {
        if (WC) WC->DestroyComponent();
    }
    WheelComps.Reset();
    CohSteerWheelIndices.Reset();
    CohWheelBaseYawDeg.Reset();
    CohDamageMIDs.Reset();
    CohTrackMIDL = nullptr;
    CohTrackMIDR = nullptr;
    bResolvedCohVehicle = false;
    bCohTrackedVehicle = false;
    bCohIsAntiAir = false;
    CohGunPitchDeg = 0.f;
    CohWheelSpinDeg = 0.f;
    CohTrackScrollL = 0.f;
    CohTrackScrollR = 0.f;
    CohLastDamageScorch = -1.f;
    CohLastYawDeg = static_cast<float>(GetActorRotation().Yaw);

    struct FCohVehSpec
    {
        const TCHAR* Name;
        bool bTracked;
        bool bAntiAir;
        float OverallLenCm;
        float WidthCm;
        float HeightCm;
        FVector TurretOffCm;
        FVector GunOffCm;
        FVector TrackOffLCm;
        FVector TrackOffRCm;
        float WheelRadiusCm;
        float TrackHalfGaugeCm;
        TArray<FVector> WheelsL;
        TArray<FVector> WheelsR;
        TArray<int32> SteerAxles;
    };
    bool bHasCohSpec = false;
    FCohVehSpec ResolvedCohSpec;

    UStaticMesh* SplitHullMesh = nullptr;
    UStaticMesh* SplitTurretMesh = nullptr;
    bool bHasWave6SplitTurret = false;
    FVector Wave6TurretPivotLocalCm = FVector::ZeroVector;
    bool bResolvedCycle1DroneCarrierHD = false;
    bool bResolvedCycle3TechnicalHD = false;
    bool bResolvedCycle3DozerHD = false;
    bool bResolvedCycle4SAMLauncherHD = false;
    bool bResolvedCycle4MLRSHD = false;
    bool bResolvedCycle4MissileBoatHD = false;
    bool bResolvedCycle4RadarSiteHD = false;
    bool bResolvedCycle5StealthJetHD = false;
    bool bResolvedCycle5GunshipHD = false;
    bool bResolvedCycle5DestroyerHD = false;
    bool bResolvedCycle5IFVHD = false;
    bool bResolvedCycle6MBTWestHD = false;
    bool bResolvedCycle6MBTEastHD = false;
    bool bResolvedCycle6JLTVMRAPHD = false;
    bool bResolvedCycle6HEMTTSupplyHD = false;
    bool bResolvedCycle7SPGHowitzerHD = false;
    bool bResolvedCycle7SubmarineHD = false;
    bool bResolvedCycle7CarrierHD = false;
    bool bResolvedCycle7HeavyBomberHD = false;
    bool bResolvedCycle8AirliftHD = false;
    bool bResolvedCycle8LandingCraftHD = false;
    bool bResolvedCycle8EWVehicleHD = false;
    bool bResolvedCycle8SuperTankHD = false;
    bool bResolvedNationLeaderHD = false;
    bool bResolvedCycle9LeaderHD = false;
    bool bResolvedCycle9AutocannonBunkerHD = false;
    bool bResolvedCycle9MissileBatteryHD = false;
    bool bResolvedCycle10InfantryHD = false;
    bool bResolvedCycle10SniperHD = false;
    bool bResolvedMissileSiloHD = false;
    bool bResolvedAuthoredDesertBuilding = false;
    float AuthoredBuildingScale = 1.0f;
    bIsHeavySPGHowitzer = false;
    bHasApsSystem = false;
    bIsEWVehicleUnit = false;
    bIsAirliftTransport = false;
    FireRecoilDuration = 0.42f;
    FireRecoilKickDeg = 4.8f;
    TArray<UStaticMesh*> LoadedMeshes;
    if (GM)
    {
        auto ResolveWave5Mesh = [&](const FString& BasePath) -> UStaticMesh*
        {
            if (BasePath.IsEmpty()) return nullptr;
            if (UStaticMesh* M = GM->ResolveMesh(BasePath, NAME_None))
            {
                return M;
            }
            if (!BasePath.Contains(TEXT("/StaticMeshes/")))
            {
                const FString ShortName = FPackageName::GetShortName(BasePath);
                if (!ShortName.IsEmpty())
                {
                    const FString Nested = FString::Printf(TEXT("%s/StaticMeshes/%s"), *BasePath, *ShortName);
                    if (UStaticMesh* M = GM->ResolveMesh(Nested, NAME_None))
                    {
                        return M;
                    }
                }
            }
            return nullptr;
        };

        TSet<FString> SeenKeys;
        TSet<UStaticMesh*> SeenMeshes;
        auto TryAddMeshKey = [&](const FString& RawKey)
        {
            const FString Clean = RawKey.TrimStartAndEnd();
            if (Clean.IsEmpty()) return;
            const FString Norm = Clean.ToLower();
            if (SeenKeys.Contains(Norm)) return;
            SeenKeys.Add(Norm);
            if (UStaticMesh* M = GM->ResolveMesh(Clean, NAME_None))
            {
                if (!SeenMeshes.Contains(M))
                {
                    SeenMeshes.Add(M);
                    LoadedMeshes.Add(M);
                }
            }
        };

        const FString RawMeshKeyL = (!Def.MeshKey.IsEmpty()
            ? Def.MeshKey
            : (Def.SubMeshKeys.Num() > 0 ? Def.SubMeshKeys[0] : FString())).ToLower();
        FString MeshShortL = FPackageName::GetShortName(RawMeshKeyL).ToLower();
        {
            int32 DotIdx = INDEX_NONE;
            if (MeshShortL.FindChar(TEXT('.'), DotIdx))
            {
                MeshShortL = MeshShortL.Left(DotIdx);
            }
        }
        const FString ClsL = Def.Cls.ToString().ToLower();
        const FString KeyL = Def.Key.ToString().ToLower();
        const FString NameL = Def.Name.ToLower();

        // Wave B1 Authored Desert Map FOB structures (/Game/Environment/Desert/Kit/Meshes/): true 1:1 scale, zero legacy slabs!
        // Cycle 9 HD Frontline Base Defenses (Autocannon Bunker & Stationary SAM Missile Battery) +
        // Cycle 4 HD Radar Site (buildings with b_radar / radar key) + Wave 5 Bloc Buildings
        if (Def.Category == EWW3Category::Building)
        {
            // Animated Strategic Missile Silo (uplink): probe dedicated silo base FIRST (fallback cleanly to Bloc uplink if missing)
            if (KeyL == TEXT("uplink"))
            {
                const FString SiloBasePath(TEXT("/Game/Assets/Cycle1/SM_WW3_MissileSilo_Base"));
                if (UStaticMesh* SiloBaseMesh = ResolveWave5Mesh(SiloBasePath))
                {
                    SeenKeys.Add(SiloBasePath.ToLower());
                    SeenMeshes.Add(SiloBaseMesh);
                    LoadedMeshes.Add(SiloBaseMesh);
                    bResolvedMissileSiloHD = true;
                }
            }

            if (LoadedMeshes.Num() == 0 && GM->bIsAuthoredMap)
            {
                const EWW3VisualBloc BldgBloc = FWW3FactionVisualRegistry::ResolveBloc(FactionKey);
                const FString BldgFK = FactionKey.ToString().ToUpper();
                const bool bIsWestFOB = (BldgBloc == EWW3VisualBloc::WesternNATO)
                    || BldgFK == TEXT("US") || BldgFK == TEXT("GB") || BldgFK == TEXT("FR")
                    || BldgFK == TEXT("DE") || BldgFK == TEXT("IL") || BldgFK == TEXT("UA");

                FString KitPkgPath;
                float KitScale = 1.0f;
                if (KeyL == TEXT("hq"))
                {
                    KitPkgPath = bIsWestFOB
                        ? TEXT("/Game/Environment/Desert/Kit/Meshes/SM_Hangar_Quonset")
                        : TEXT("/Game/Environment/Desert/Kit/Meshes/SM_House2F_Intact");
                }
                else if (KeyL == TEXT("barracks"))
                {
                    KitPkgPath = bIsWestFOB
                        ? TEXT("/Game/Environment/Desert/Kit/Meshes/SM_Tent_GPMedium")
                        : TEXT("/Game/Environment/Desert/Kit/Meshes/SM_House1F_Courtyard");
                }
                else if (KeyL == TEXT("factory") || KeyL == TEXT("warfactory"))
                {
                    KitPkgPath = TEXT("/Game/Environment/Desert/Kit/Meshes/SM_Hangar_Quonset");
                }
                else if (KeyL == TEXT("gen") || KeyL == TEXT("power"))
                {
                    if (FPackageName::DoesPackageExist(TEXT("/Game/Environment/Desert/Kit/Meshes/SM_Prop_Generator")))
                    {
                        KitPkgPath = TEXT("/Game/Environment/Desert/Kit/Meshes/SM_Prop_Generator");
                        KitScale = 1.6f;
                    }
                    else
                    {
                        KitPkgPath = TEXT("/Game/Environment/Desert/Kit/Meshes/SM_Refinery_TankHoriz");
                        KitScale = 1.0f;
                    }
                }
                else if (KeyL == TEXT("supply") || KeyL == TEXT("depot") || KeyL == TEXT("econ") || KeyL == TEXT("refinery"))
                {
                    KitPkgPath = bIsWestFOB
                        ? TEXT("/Game/Environment/Desert/Kit/Meshes/SM_Container20_Tan")
                        : TEXT("/Game/Environment/Desert/Kit/Meshes/SM_Container20_Green");
                }
                else if (KeyL == TEXT("turret") || KeyL == TEXT("defense"))
                {
                    // Skip legacy wooden watchtower on authored desert maps -> fall through to rotating Wave6_Turrets/SM_WW3_Def_AutocannonBunker_HD!
                    KitPkgPath.Empty();
                }
                else if (KeyL == TEXT("bunker") || KeyL == TEXT("pillbox") || KeyL == TEXT("gun"))
                {
                    KitPkgPath = TEXT("/Game/Environment/Desert/Kit/Meshes/SM_Sandbag_MGNest");
                }

                if (!KitPkgPath.IsEmpty() && FPackageName::DoesPackageExist(KitPkgPath))
                {
                    if (UStaticMesh* KitMesh = ResolveWave5Mesh(KitPkgPath))
                    {
                        SeenKeys.Add(KitPkgPath.ToLower());
                        SeenMeshes.Add(KitMesh);
                        LoadedMeshes.Add(KitMesh);
                        bResolvedAuthoredDesertBuilding = true;
                        AuthoredBuildingScale = KitScale;
                    }
                }
            }

            if (LoadedMeshes.Num() == 0)
            {
                auto TryLoadWave6BldgSplit = [&](const TCHAR* Stem, const FVector& PivotCm, bool bRadarSpin) -> bool
                {
                    const FString HullP = FString::Printf(TEXT("/Game/Assets/Wave6_Turrets/%s_Hull"), Stem);
                    const FString TurP  = FString::Printf(TEXT("/Game/Assets/Wave6_Turrets/%s_Turret"), Stem);
                    UStaticMesh* HM = ResolveWave5Mesh(HullP);
                    UStaticMesh* TM = ResolveWave5Mesh(TurP);
                    if (HM && TM)
                    {
                        SeenKeys.Add(HullP.ToLower());
                        SeenMeshes.Add(HM);
                        LoadedMeshes.Add(HM);
                        SplitHullMesh = HM;
                        SplitTurretMesh = TM;
                        bHasWave6SplitTurret = true;
                        Wave6TurretPivotLocalCm = PivotCm;
                        bSpinningRadarTurret = bRadarSpin;
                        return true;
                    }
                    return false;
                };

                const bool bWantsRadarSiteHD =
                    (KeyL == TEXT("radar") || KeyL == TEXT("radio") || MeshShortL == TEXT("b_radar") || RawMeshKeyL.Contains(TEXT("b_radar")));
                if (bWantsRadarSiteHD)
                {
                    if (TryLoadWave6BldgSplit(TEXT("SM_WW3_Unit_RadarSite_HD"), FVector(-72.0, -45.0, 650.0), true))
                    {
                        bResolvedCycle4RadarSiteHD = true;
                    }
                    else
                    {
                        const FString RadarHDPath(TEXT("/Game/Assets/Cycle4/SM_WW3_Unit_RadarSite_HD"));
                        if (UStaticMesh* RadarHDMesh = ResolveWave5Mesh(RadarHDPath))
                        {
                            SeenKeys.Add(RadarHDPath.ToLower());
                            SeenMeshes.Add(RadarHDMesh);
                            LoadedMeshes.Add(RadarHDMesh);
                            bResolvedCycle4RadarSiteHD = true;
                        }
                    }
                }
            }
            if (LoadedMeshes.Num() == 0)
            {
                auto TryLoadWave6DefSplit = [&](const TCHAR* Stem, const FVector& PivotCm) -> bool
                {
                    const FString HullP = FString::Printf(TEXT("/Game/Assets/Wave6_Turrets/%s_Hull"), Stem);
                    const FString TurP  = FString::Printf(TEXT("/Game/Assets/Wave6_Turrets/%s_Turret"), Stem);
                    UStaticMesh* HM = ResolveWave5Mesh(HullP);
                    UStaticMesh* TM = ResolveWave5Mesh(TurP);
                    if (HM && TM)
                    {
                        SeenKeys.Add(HullP.ToLower());
                        SeenMeshes.Add(HM);
                        LoadedMeshes.Add(HM);
                        SplitHullMesh = HM;
                        SplitTurretMesh = TM;
                        bHasWave6SplitTurret = true;
                        Wave6TurretPivotLocalCm = PivotCm;
                        return true;
                    }
                    return false;
                };

                const bool bWantsSAMBatteryHD =
                    KeyL == TEXT("sam") || KeyL == TEXT("dsam") || KeyL == TEXT("idome")
                    || KeyL == TEXT("s400") || KeyL == TEXT("bavar") || KeyL == TEXT("hq9")
                    || Def.bIronDome;
                const bool bWantsAutocannonBunkerHD = !bWantsSAMBatteryHD && (
                    KeyL == TEXT("turret") || KeyL == TEXT("gun")
                    || KeyL == TEXT("bunker") || KeyL == TEXT("pillbox"));
                if (bWantsSAMBatteryHD)
                {
                    if (TryLoadWave6DefSplit(TEXT("SM_WW3_Def_MissileBattery_HD"), FVector(75.0, -34.0, 72.0)))
                    {
                        bResolvedCycle9MissileBatteryHD = true;
                    }
                    else
                    {
                        const FString SamDefHDPath(TEXT("/Game/Assets/Cycle9/SM_WW3_Def_MissileBattery_HD"));
                        if (UStaticMesh* SamDefHDMesh = ResolveWave5Mesh(SamDefHDPath))
                        {
                            SeenKeys.Add(SamDefHDPath.ToLower());
                            SeenMeshes.Add(SamDefHDMesh);
                            LoadedMeshes.Add(SamDefHDMesh);
                            bResolvedCycle9MissileBatteryHD = true;
                        }
                    }
                }
                else if (bWantsAutocannonBunkerHD)
                {
                    if (TryLoadWave6DefSplit(TEXT("SM_WW3_Def_AutocannonBunker_HD"), FVector(-0.5, 0.0, 248.0)))
                    {
                        bResolvedCycle9AutocannonBunkerHD = true;
                    }
                    else
                    {
                        const FString GunDefHDPath(TEXT("/Game/Assets/Cycle9/SM_WW3_Def_AutocannonBunker_HD"));
                        if (UStaticMesh* GunDefHDMesh = ResolveWave5Mesh(GunDefHDPath))
                        {
                            SeenKeys.Add(GunDefHDPath.ToLower());
                            SeenMeshes.Add(GunDefHDMesh);
                            LoadedMeshes.Add(GunDefHDMesh);
                            bResolvedCycle9AutocannonBunkerHD = true;
                        }
                    }
                }
            }
            if (LoadedMeshes.Num() == 0)
            {
                const FString BlocPath = FWW3FactionVisualRegistry::ResolveBuildingMeshPath(FactionKey, Def.Key);
                if (UStaticMesh* BlocMesh = ResolveWave5Mesh(BlocPath))
                {
                    SeenKeys.Add(BlocPath.ToLower());
                    SeenMeshes.Add(BlocMesh);
                    LoadedMeshes.Add(BlocMesh);
                }
            }
        }
        // Cycle-1 Hyper-Realistic Drones (FPV Quadrotor, Shahed-136 Delta-Wing, Reaper/TB2/Orion UCAV)
        else if (Def.Category == EWW3Category::Aircraft && IsDroneAircraft())
        {
            const FString UK = KeyL;
            const FString MK = Def.MeshKey.ToLower();
            FString Cycle1DronePath;
            if (IsFPVDrone() || UK.Contains(TEXT("recon")))
            {
                Cycle1DronePath = TEXT("/Game/Assets/Cycle1/SM_WW3_Drone_FPV");
            }
            else if (IsSuicideDrone()
                || UK.Contains(TEXT("shahed")) || UK.Contains(TEXT("geran")) || UK.Contains(TEXT("sammad"))
                || NameL.Contains(TEXT("shahed")) || NameL.Contains(TEXT("geran")) || NameL.Contains(TEXT("sammad"))
                || MK.Contains(TEXT("shahed")) || MK.Contains(TEXT("geran")) || MK.Contains(TEXT("sammad")))
            {
                Cycle1DronePath = TEXT("/Game/Assets/Cycle1/SM_WW3_Drone_Shahed");
            }
            else if (UK == TEXT("uav") || UK == TEXT("tb2")
                || NameL.Contains(TEXT("reaper")) || NameL.Contains(TEXT("tb2")) || NameL.Contains(TEXT("orion")) || NameL.Contains(TEXT("gaza"))
                || MK.Contains(TEXT("reaper")) || MK.Contains(TEXT("tb2")) || MK.Contains(TEXT("orion")))
            {
                Cycle1DronePath = TEXT("/Game/Assets/Cycle1/SM_WW3_Drone_Reaper");
            }
            else
            {
                Cycle1DronePath = TEXT("/Game/Assets/Cycle1/SM_WW3_Drone_Shahed");
            }
            if (UStaticMesh* DroneMesh = ResolveWave5Mesh(Cycle1DronePath))
            {
                SeenKeys.Add(Cycle1DronePath.ToLower());
                SeenMeshes.Add(DroneMesh);
                LoadedMeshes.Add(DroneMesh);
            }
        }
        // Cycle 8 HD Heavy Airlift Transport (fixed-wing c17 ONLY!) + Cycle 7 HD Strategic Heavy Bomber / AC-130 + Cycle 5 HD Supersonic Stealth Jet & Helicopters
        else if (Def.Category == EWW3Category::Aircraft && !IsDroneAircraft() && LoadedMeshes.Num() == 0)
        {
            const bool bWantsAirliftHD = (KeyL == TEXT("c17"));
            if (bWantsAirliftHD)
            {
                const FString AirliftHDPath(TEXT("/Game/Assets/Cycle8/SM_WW3_Unit_Airlift_HD"));
                if (UStaticMesh* AirliftHDMesh = ResolveWave5Mesh(AirliftHDPath))
                {
                    SeenKeys.Add(AirliftHDPath.ToLower());
                    SeenMeshes.Add(AirliftHDMesh);
                    LoadedMeshes.Add(AirliftHDMesh);
                    bResolvedCycle8AirliftHD = true;
                    bIsAirliftTransport = true;
                }
            }
            if (LoadedMeshes.Num() == 0 && IsJetAircraft())
            {
                const bool bWantsHeavyBomberHD =
                    KeyL == TEXT("bomber") || ClsL == TEXT("bomber") || KeyL == TEXT("ac130")
                    || KeyL == TEXT("b2") || KeyL == TEXT("b21") || KeyL == TEXT("tu160")
                    || NameL.Contains(TEXT("bomber")) || NameL.Contains(TEXT("b-2")) || NameL.Contains(TEXT("b-21"))
                    || NameL.Contains(TEXT("raider")) || NameL.Contains(TEXT("spirit"));
                if (bWantsHeavyBomberHD)
                {
                    if (KeyL == TEXT("ac130"))
                    {
                        const FString AC130HDPath(TEXT("/Game/Assets/Wave7/SM_WW3_Unit_AC130_Gunship_HD"));
                        if (UStaticMesh* AC130Mesh = ResolveWave5Mesh(AC130HDPath))
                        {
                            SeenKeys.Add(AC130HDPath.ToLower());
                            SeenMeshes.Add(AC130Mesh);
                            LoadedMeshes.Add(AC130Mesh);
                            bResolvedCycle7HeavyBomberHD = true;
                        }
                    }
                    if (LoadedMeshes.Num() == 0)
                    {
                        const FString BomberHDPath(TEXT("/Game/Assets/Cycle7/SM_WW3_Unit_HeavyBomber_HD"));
                        if (UStaticMesh* BomberHDMesh = ResolveWave5Mesh(BomberHDPath))
                        {
                            SeenKeys.Add(BomberHDPath.ToLower());
                            SeenMeshes.Add(BomberHDMesh);
                            LoadedMeshes.Add(BomberHDMesh);
                            bResolvedCycle7HeavyBomberHD = true;
                        }
                    }
                }
                if (LoadedMeshes.Num() == 0)
                {
                    const bool bWantsStealthJetHD =
                        !bWantsAirliftHD
                        && (MeshShortL == TEXT("jet") || RawMeshKeyL == TEXT("jet")
                            || MeshShortL == TEXT("m_f18") || RawMeshKeyL.Contains(TEXT("m_f18"))
                            || MeshShortL == TEXT("m_j10") || RawMeshKeyL.Contains(TEXT("m_j10"))
                            || NameL.Contains(TEXT("f-35")) || NameL.Contains(TEXT("f-22"))
                            || NameL.Contains(TEXT("j-20")) || NameL.Contains(TEXT("su-57"))
                            || NameL.Contains(TEXT("stealth")));
                    if (bWantsStealthJetHD)
                    {
                        const FString JetHDPath(TEXT("/Game/Assets/Cycle5/SM_WW3_Unit_StealthJet_HD"));
                        if (UStaticMesh* JetHDMesh = ResolveWave5Mesh(JetHDPath))
                        {
                            SeenKeys.Add(JetHDPath.ToLower());
                            SeenMeshes.Add(JetHDMesh);
                            LoadedMeshes.Add(JetHDMesh);
                            bResolvedCycle5StealthJetHD = true;
                        }
                    }
                }
            }
            else if (LoadedMeshes.Num() == 0 && IsHeliAircraft())
            {
                // Keep all 31 transport/heavy-lift helicopters (airlift UH-60/Mi-8, heavylift CH-47/Mi-26) AND attack helis on rotorcraft meshes!
                const bool bWantsHeliHD =
                    !bWantsAirliftHD
                    && (KeyL == TEXT("airlift") || KeyL == TEXT("heavylift")
                        || MeshShortL == TEXT("heli") || RawMeshKeyL == TEXT("heli")
                        || MeshShortL == TEXT("m_mi24") || RawMeshKeyL.Contains(TEXT("m_mi24"))
                        || ClsL == TEXT("heli"));
                if (bWantsHeliHD)
                {
                    if (KeyL == TEXT("airlift"))
                    {
                        const FString TransHeliPath(TEXT("/Game/Assets/Wave7/SM_WW3_Unit_TransportHeli_HD"));
                        if (UStaticMesh* TransHeliMesh = ResolveWave5Mesh(TransHeliPath))
                        {
                            SeenKeys.Add(TransHeliPath.ToLower());
                            SeenMeshes.Add(TransHeliMesh);
                            LoadedMeshes.Add(TransHeliMesh);
                            bResolvedCycle5GunshipHD = true;
                            bIsAirliftTransport = true;
                        }
                    }
                    else if (KeyL == TEXT("heavylift"))
                    {
                        bHasTandemRotors = true;
                        bIsAirliftTransport = true;
                        const FString HeavyHeliPath(TEXT("/Game/Assets/Wave7/SM_WW3_Unit_HeavyLiftHeli_HD"));
                        if (UStaticMesh* HeavyHeliMesh = ResolveWave5Mesh(HeavyHeliPath))
                        {
                            SeenKeys.Add(HeavyHeliPath.ToLower());
                            SeenMeshes.Add(HeavyHeliMesh);
                            LoadedMeshes.Add(HeavyHeliMesh);
                            bResolvedCycle5GunshipHD = true;
                        }
                    }
                    if (LoadedMeshes.Num() == 0)
                    {
                        const FString GunshipHDPath(TEXT("/Game/Assets/Cycle5/SM_WW3_Unit_Gunship_HD"));
                        if (UStaticMesh* GunshipHDMesh = ResolveWave5Mesh(GunshipHDPath))
                        {
                            SeenKeys.Add(GunshipHDPath.ToLower());
                            SeenMeshes.Add(GunshipHDMesh);
                            LoadedMeshes.Add(GunshipHDMesh);
                            bResolvedCycle5GunshipHD = true;
                        }
                        else if (UStaticMesh* FallbackHeli = ResolveWave5Mesh(TEXT("/Game/Assets/BakedModels/heli/heli/StaticMeshes/heli")))
                        {
                            SeenKeys.Add(TEXT("/game/assets/bakedmodels/heli/heli/staticmeshes/heli"));
                            SeenMeshes.Add(FallbackHeli);
                            LoadedMeshes.Add(FallbackHeli);
                        }
                    }
                }
            }
        }
        // Wave A CoH modular desert vehicles (/Game/Vehicles/Coh/<Vehicle>/): exact 1:1 cm scale with separate Hull/Turret/Gun/Tracks/Wheels.
        // Wave 6 Faction Visual Uniqueness: real-world M1A2 Abrams/Bradley operators (US, SA, EG) get CoH Abrams/Bradley,
        // European/Modern NATO & Pacific (DE, FR, GB, IL, UA, TR, AE, JP, KR) fall through to split-turret MBT_West_HD & IFV_HD (Leopard/Leclerc/Merkava/K2 silhouettes!),
        // Modern Eurasian/Indo-Pak armor (RU, CN, KP, IN, PK) falls through to split-turret MBT_East_HD (T-90M/Type-99A ERA silhouette!),
        // and Axis of Resistance (IR, RS, DW, RV, OB) uses rugged CoH T55A/T72A/BMP1/BTR80/Hilux Technicals + 8x8 Drone Carrier!
        if (Def.Category == EWW3Category::Vehicle && LoadedMeshes.Num() == 0)
        {
            const EWW3VisualBloc CohBloc = FWW3FactionVisualRegistry::ResolveBloc(FactionKey);
            const FString FK = FactionKey.ToString().ToUpper();
            const bool bUsesAbramsDoctrine = (FK == TEXT("US") || FK == TEXT("SA") || FK == TEXT("EG"));
            const bool bIsAxisAsymSide = (CohBloc == EWW3VisualBloc::AxisResistance)
                || FK == TEXT("IR") || FK == TEXT("RS") || FK == TEXT("DW") || FK == TEXT("RV") || FK == TEXT("OB");
            const bool bIsSovietIFVOperator = bIsAxisAsymSide || FK == TEXT("RU") || FK == TEXT("KP");
            const bool bIsSuperTank = KeyL == TEXT("super_tank") || KeyL == TEXT("dreadnought") || KeyL == TEXT("supertank") || KeyL == TEXT("heavy_tank") || KeyL == TEXT("overlord");

            const TCHAR* CohName = nullptr;
            if (!bIsSuperTank)
            {
                if (bUsesAbramsDoctrine)
                {
                    if (RawMeshKeyL.Contains(TEXT("m_abrams")) || ((ClsL == TEXT("tank") || KeyL == TEXT("tank") || KeyL == TEXT("mbt") || KeyL == TEXT("dtank")) && !NameL.Contains(TEXT("technical"))))
                    {
                        CohName = TEXT("M1A2_Abrams");
                    }
                    else if (ClsL == TEXT("ifv") || KeyL == TEXT("ifv") || KeyL == TEXT("bradley") || NameL.Contains(TEXT("bradley")))
                    {
                        CohName = TEXT("M2A3_Bradley");
                    }
                    else if (ClsL == TEXT("apc") || KeyL == TEXT("apc") || ClsL == TEXT("recon") || KeyL == TEXT("recon")
                        || KeyL.Contains(TEXT("lav")) || NameL.Contains(TEXT("lav-25")) || NameL.Contains(TEXT("lav25")) || NameL.Contains(TEXT("stryker")))
                    {
                        if (ClsL != TEXT("aa") && KeyL != TEXT("aa") && KeyL != TEXT("dsam"))
                        {
                            CohName = TEXT("LAV25");
                        }
                    }
                    else if (ClsL == TEXT("jeep") || KeyL == TEXT("jeep") || KeyL == TEXT("raidlead")
                        || RawMeshKeyL.Contains(TEXT("humvee")) || RawMeshKeyL.Contains(TEXT("m_humvee"))
                        || RawMeshKeyL.Contains(TEXT("jltv")) || RawMeshKeyL.Contains(TEXT("mrap")))
                    {
                        CohName = TEXT("M1151_Humvee");
                    }
                }
                else if (bIsAxisAsymSide)
                {
                    const bool bIsTechAA = (KeyL != TEXT("raidlead")) && (NameL.Contains(TEXT("zu-23")) || NameL.Contains(TEXT("zu23"))
                        || ((CohBloc == EWW3VisualBloc::AxisResistance) && (ClsL == TEXT("aa") || KeyL == TEXT("aa") || KeyL == TEXT("dsam"))));
                    const bool bIsTechnical = RawMeshKeyL.Contains(TEXT("m_hilux")) || RawMeshKeyL.Contains(TEXT("technical"))
                        || ClsL == TEXT("technical") || ClsL == TEXT("jeep") || KeyL == TEXT("jeep") || KeyL == TEXT("raidlead")
                        || (NameL.Contains(TEXT("technical")) && !RawMeshKeyL.Contains(TEXT("m_t72")));
                    if (bIsTechAA)
                    {
                        CohName = TEXT("Hilux_ZU23");
                    }
                    else if (bIsTechnical)
                    {
                        CohName = TEXT("Hilux_DShK");
                    }
                    else if (ClsL == TEXT("tank") || KeyL == TEXT("tank") || KeyL == TEXT("mbt") || KeyL == TEXT("dtank")
                        || RawMeshKeyL.Contains(TEXT("m_t55")) || RawMeshKeyL.Contains(TEXT("m_t62"))
                        || RawMeshKeyL.Contains(TEXT("m_t72")) || RawMeshKeyL.Contains(TEXT("m_t90")))
                    {
                        const bool bWantsCheapT55 = RawMeshKeyL.Contains(TEXT("m_t55")) || RawMeshKeyL.Contains(TEXT("m_t62"))
                            || KeyL == TEXT("t55") || KeyL == TEXT("ltank")
                            || NameL.Contains(TEXT("t-55")) || NameL.Contains(TEXT("t55")) || NameL.Contains(TEXT("t-62"))
                            || (KeyL == TEXT("dtank") && CohBloc == EWW3VisualBloc::AxisResistance);
                        CohName = bWantsCheapT55 ? TEXT("T55A") : TEXT("T72A");
                    }
                    else if (ClsL == TEXT("ifv") || KeyL == TEXT("ifv") || KeyL == TEXT("bmp") || NameL.Contains(TEXT("bmp")))
                    {
                        CohName = TEXT("BMP1");
                    }
                    else if (ClsL == TEXT("apc") || KeyL == TEXT("apc") || KeyL == TEXT("btr") || NameL.Contains(TEXT("btr")))
                    {
                        CohName = TEXT("BTR80");
                    }
                }
                else if (bIsSovietIFVOperator)
                {
                    if (ClsL == TEXT("ifv") || KeyL == TEXT("ifv") || KeyL == TEXT("bmp") || NameL.Contains(TEXT("bmp")))
                    {
                        CohName = TEXT("BMP1");
                    }
                    else if (ClsL == TEXT("apc") || KeyL == TEXT("apc") || KeyL == TEXT("btr") || NameL.Contains(TEXT("btr")))
                    {
                        CohName = TEXT("BTR80");
                    }
                }
            }

            if (CohName)
            {
                const FString HullPath = FString::Printf(TEXT("/Game/Vehicles/Coh/%s/SM_%s_Hull"), CohName, CohName);
                if (UStaticMesh* CohHull = ResolveWave5Mesh(HullPath))
                {
                    FCohVehSpec S;
                    S.Name = CohName;
                    S.bTracked = false;
                    S.bAntiAir = false;
                    S.TrackOffLCm = FVector::ZeroVector;
                    S.TrackOffRCm = FVector::ZeroVector;
                    auto MakePair = [&](const TArray<float>& Xs, float YAbs, float Z)
                    {
                        S.WheelsL.Reset(); S.WheelsR.Reset();
                        for (float X : Xs) { S.WheelsL.Add(FVector(X, YAbs, Z)); S.WheelsR.Add(FVector(X, -YAbs, Z)); }
                    };
                    if (FCString::Strcmp(CohName, TEXT("M1A2_Abrams")) == 0)
                    {
                        S.bTracked = true; S.OverallLenCm = 977.f; S.WidthCm = 366.f; S.HeightCm = 244.f;
                        S.TurretOffCm = FVector(28.f, 0.f, 148.f); S.GunOffCm = FVector(134.f, 0.f, 44.f);
                        S.TrackOffLCm = FVector(0.f, 143.f, 60.f); S.TrackOffRCm = FVector(0.f, -143.f, 60.f);
                        S.WheelRadiusCm = 32.f; S.TrackHalfGaugeCm = 143.f;
                        MakePair({242.f, 166.f, 88.f, 10.f, -68.f, -146.f, -224.f}, 143.f, 35.5f);
                    }
                    else if (FCString::Strcmp(CohName, TEXT("M2A3_Bradley")) == 0)
                    {
                        S.bTracked = true; S.OverallLenCm = 695.f; S.WidthCm = 360.f; S.HeightCm = 298.f;
                        S.TurretOffCm = FVector(-18.f, 0.f, 172.f); S.GunOffCm = FVector(90.f, 6.f, 36.f);
                        S.TrackOffLCm = FVector(0.f, 129.f, 55.f); S.TrackOffRCm = FVector(0.f, -129.f, 55.f);
                        S.WheelRadiusCm = 30.5f; S.TrackHalfGaugeCm = 129.f;
                        MakePair({184.f, 104.f, 24.f, -56.f, -136.f, -208.f}, 129.f, 33.5f);
                    }
                    else if (FCString::Strcmp(CohName, TEXT("LAV25")) == 0)
                    {
                        S.OverallLenCm = 665.f; S.WidthCm = 250.f; S.HeightCm = 269.f;
                        S.TurretOffCm = FVector(35.f, 0.f, 188.f); S.GunOffCm = FVector(83.f, 0.f, 36.f);
                        S.WheelRadiusCm = 48.f; S.SteerAxles = {0, 1};
                        MakePair({215.f, 92.f, -78.f, -202.f}, 109.f, 48.f);
                    }
                    else if (FCString::Strcmp(CohName, TEXT("M1151_Humvee")) == 0)
                    {
                        S.OverallLenCm = 493.f; S.WidthCm = 231.f; S.HeightCm = 258.f;
                        S.TurretOffCm = FVector(-28.f, 0.f, 193.f); S.GunOffCm = FVector(32.f, 0.f, 43.f);
                        S.WheelRadiusCm = 45.f; S.SteerAxles = {0};
                        MakePair({165.f, -165.f}, 96.f, 45.f);
                    }
                    else if (FCString::Strcmp(CohName, TEXT("T72A")) == 0)
                    {
                        S.bTracked = true; S.OverallLenCm = 953.f; S.WidthCm = 359.f; S.HeightCm = 219.f;
                        S.TurretOffCm = FVector(18.f, 0.f, 132.f); S.GunOffCm = FVector(118.f, 0.f, 40.f);
                        S.TrackOffLCm = FVector(0.f, 140.f, 62.f); S.TrackOffRCm = FVector(0.f, -140.f, 62.f);
                        S.WheelRadiusCm = 37.5f; S.TrackHalfGaugeCm = 140.f;
                        MakePair({202.f, 122.f, 42.f, -38.f, -118.f, -196.f}, 140.f, 40.5f);
                    }
                    else if (FCString::Strcmp(CohName, TEXT("T55A")) == 0)
                    {
                        S.bTracked = true; S.OverallLenCm = 900.f; S.WidthCm = 327.f; S.HeightCm = 235.f;
                        S.TurretOffCm = FVector(12.f, 0.f, 138.f); S.GunOffCm = FVector(104.f, 0.f, 38.f);
                        S.TrackOffLCm = FVector(0.f, 132.f, 65.f); S.TrackOffRCm = FVector(0.f, -132.f, 65.f);
                        S.WheelRadiusCm = 41.5f; S.TrackHalfGaugeCm = 132.f;
                        MakePair({198.f, 72.f, -22.f, -116.f, -206.f}, 132.f, 44.5f);
                    }
                    else if (FCString::Strcmp(CohName, TEXT("BMP1")) == 0)
                    {
                        S.bTracked = true; S.OverallLenCm = 674.f; S.WidthCm = 294.f; S.HeightCm = 207.f;
                        S.TurretOffCm = FVector(-55.f, 0.f, 148.f); S.GunOffCm = FVector(89.f, 0.f, 24.f);
                        S.TrackOffLCm = FVector(0.f, 126.f, 50.f); S.TrackOffRCm = FVector(0.f, -126.f, 50.f);
                        S.WheelRadiusCm = 27.5f; S.TrackHalfGaugeCm = 126.f;
                        MakePair({198.f, 118.f, 38.f, -42.f, -122.f, -200.f}, 126.f, 30.5f);
                    }
                    else if (FCString::Strcmp(CohName, TEXT("BTR80")) == 0)
                    {
                        S.OverallLenCm = 765.f; S.WidthCm = 290.f; S.HeightCm = 235.f;
                        S.TurretOffCm = FVector(118.f, 0.f, 182.f); S.GunOffCm = FVector(50.f, 0.f, 26.f);
                        S.WheelRadiusCm = 52.f; S.SteerAxles = {0, 1};
                        MakePair({228.f, 88.f, -82.f, -218.f}, 124.f, 52.f);
                    }
                    else if (FCString::Strcmp(CohName, TEXT("Hilux_DShK")) == 0)
                    {
                        S.OverallLenCm = 515.f; S.WidthCm = 192.f; S.HeightCm = 248.f;
                        S.TurretOffCm = FVector(-156.f, 0.f, 172.f); S.GunOffCm = FVector(14.f, 0.f, 26.f);
                        S.WheelRadiusCm = 39.f; S.SteerAxles = {0};
                        MakePair({156.f, -148.f}, 78.f, 39.f);
                    }
                    else if (FCString::Strcmp(CohName, TEXT("Hilux_ZU23")) == 0)
                    {
                        S.bAntiAir = true;
                        S.OverallLenCm = 525.f; S.WidthCm = 192.f; S.HeightCm = 278.f;
                        S.TurretOffCm = FVector(-128.f, 0.f, 86.f); S.GunOffCm = FVector(8.f, 0.f, 88.f);
                        S.WheelRadiusCm = 39.f; S.SteerAxles = {0};
                        MakePair({156.f, -148.f}, 78.f, 39.f);
                    }
                    SeenKeys.Add(HullPath.ToLower());
                    SeenMeshes.Add(CohHull);
                    LoadedMeshes.Add(CohHull);
                    bResolvedCohVehicle = true;
                    bCohTrackedVehicle = S.bTracked;
                    bCohIsAntiAir = S.bAntiAir;
                    CohWheelRadiusCm = S.WheelRadiusCm;
                    CohTrackHalfGaugeCm = S.TrackHalfGaugeCm;
                    ResolvedCohSpec = MoveTemp(S);
                    bHasCohSpec = true;
                }
            }
        }
        // Cycle 3, Cycle 4 & Cycle 5 HD Ground Vehicles: Technical, Dozer, Counter-Battery Radar, MLRS, Mobile SAM/AA, Tracked IFV/APC
        if (Def.Category == EWW3Category::Vehicle && LoadedMeshes.Num() == 0)
        {
            const bool bWantsTechnicalHD =
                RawMeshKeyL.Contains(TEXT("m_hilux"))
                || RawMeshKeyL.Contains(TEXT("technical"))
                || ClsL == TEXT("technical")
                || (NameL.Contains(TEXT("technical")) && !RawMeshKeyL.Contains(TEXT("m_t72")))
                || (ClsL == TEXT("jeep") && (RawMeshKeyL.IsEmpty() || RawMeshKeyL.Contains(TEXT("m_hilux")) || RawMeshKeyL.Contains(TEXT("technical"))));
            const bool bWantsDozerHD =
                RawMeshKeyL.Contains(TEXT("m_jd550"))
                || ClsL == TEXT("dozer")
                || KeyL == TEXT("dozer");
            const bool bWantsRadarVehicleHD =
                MeshShortL == TEXT("b_radar")
                || RawMeshKeyL.Contains(TEXT("b_radar"))
                || KeyL == TEXT("cbr")
                || KeyL == TEXT("radar");
            const bool bWantsDroneCarrierHD =
                KeyL == TEXT("dcarrier") || KeyL == TEXT("drone_carrier") || Def.bDroneCarrier;
            const bool bWantsMLRSHD =
                !bWantsDroneCarrierHD && (
                ClsL == TEXT("mlrs")
                || KeyL == TEXT("krb") || KeyL == TEXT("bmt")
                || KeyL.Contains(TEXT("mlrs")) || KeyL.Contains(TEXT("himars")) || KeyL.Contains(TEXT("grad"))
                || KeyL.Contains(TEXT("tornado")) || KeyL.Contains(TEXT("fajr")) || KeyL.Contains(TEXT("katyusha"))
                || KeyL.Contains(TEXT("tos")) || KeyL.Contains(TEXT("smersh")) || KeyL.Contains(TEXT("fateh"))
                || NameL.Contains(TEXT("mlrs")) || NameL.Contains(TEXT("himars")) || NameL.Contains(TEXT("grad"))
                || NameL.Contains(TEXT("tornado")) || NameL.Contains(TEXT("fajr")) || NameL.Contains(TEXT("katyusha"))
                || NameL.Contains(TEXT("tos")) || NameL.Contains(TEXT("smersh")) || NameL.Contains(TEXT("fateh"))
                || NameL.Contains(TEXT("rocket")));
            const bool bWantsSAMLauncherHD =
                !IsBuilding()
                && !bWantsRadarVehicleHD
                && KeyL != TEXT("ew")
                && KeyL != TEXT("atgm")
                && (MeshShortL == TEXT("sam") || RawMeshKeyL == TEXT("sam") || ClsL == TEXT("aa") || ClsL == TEXT("sam"));
            const bool bWantsIFVHD =
                ClsL == TEXT("ifv") || ClsL == TEXT("apc")
                || KeyL == TEXT("ifv") || KeyL == TEXT("apc")
                || KeyL == TEXT("bradley") || KeyL == TEXT("bmp")
                || NameL.Contains(TEXT(" ifv")) || NameL.EndsWith(TEXT("ifv"))
                || NameL.Contains(TEXT("bradley")) || NameL.Contains(TEXT("bmp-"));
            const EWW3VisualBloc VehBloc = FWW3FactionVisualRegistry::ResolveBloc(FactionKey);
            const bool bIsWestOrPacBloc = (VehBloc == EWW3VisualBloc::WesternNATO || VehBloc == EWW3VisualBloc::IndoPacific);
            const bool bIsEastOrAxisBloc = (VehBloc == EWW3VisualBloc::EasternEurasian || VehBloc == EWW3VisualBloc::AxisResistance);
            const bool bWantsHEMTTSupplyHD =
                KeyL == TEXT("harv") || KeyL == TEXT("ammot") || KeyL == TEXT("supply") || KeyL == TEXT("truck")
                || ClsL == TEXT("harv")
                || RawMeshKeyL.Contains(TEXT("m_deuce")) || RawMeshKeyL.Contains(TEXT("m_ural"));
            const bool bExplicitWestMBTMesh =
                RawMeshKeyL.Contains(TEXT("m_abrams")) || RawMeshKeyL.Contains(TEXT("m_leo2"))
                || RawMeshKeyL.Contains(TEXT("m_k2")) || RawMeshKeyL.Contains(TEXT("m_type10"))
                || RawMeshKeyL.Contains(TEXT("m_merkava")) || RawMeshKeyL.Contains(TEXT("m_challenger"))
                || RawMeshKeyL.Contains(TEXT("m_leclerc"));
            const bool bExplicitEastMBTMesh =
                RawMeshKeyL.Contains(TEXT("m_t72")) || RawMeshKeyL.Contains(TEXT("m_t90"))
                || RawMeshKeyL.Contains(TEXT("m_t80")) || RawMeshKeyL.Contains(TEXT("m_ztz"))
                || RawMeshKeyL.Contains(TEXT("m_oplot")) || RawMeshKeyL.Contains(TEXT("m_karrar"));
            const bool bGenericTankUnit = (ClsL == TEXT("tank") || KeyL == TEXT("tank") || KeyL == TEXT("mbt"));
            const bool bWantsMBTWestHD =
                bExplicitWestMBTMesh || (!bExplicitEastMBTMesh && bGenericTankUnit && bIsWestOrPacBloc);
            const bool bWantsMBTEastHD =
                bExplicitEastMBTMesh || (!bExplicitWestMBTMesh && bGenericTankUnit && bIsEastOrAxisBloc);
            const bool bWantsJLTVMRAPHD =
                KeyL == TEXT("atgm")
                || RawMeshKeyL.Contains(TEXT("humvee")) || RawMeshKeyL.Contains(TEXT("m_humvee"))
                || RawMeshKeyL.Contains(TEXT("jltv")) || RawMeshKeyL.Contains(TEXT("mrap"))
                || RawMeshKeyL.Contains(TEXT("tigris")) || RawMeshKeyL.Contains(TEXT("cobra"))
                || ((VehBloc != EWW3VisualBloc::AxisResistance)
                    && (ClsL == TEXT("jeep") || KeyL == TEXT("jeep") || KeyL == TEXT("recon") || ClsL == TEXT("recon")));
            const bool bWantsEWVehicleHD =
                KeyL == TEXT("ew") || ClsL == TEXT("ew")
                || NameL.Contains(TEXT("ew ")) || NameL.Contains(TEXT("jammer"))
                || NameL.Contains(TEXT("electronic")) || NameL.Contains(TEXT("krasukha"));
            const bool bWantsSuperTankHD =
                KeyL == TEXT("super_tank") || KeyL == TEXT("dreadnought") || KeyL == TEXT("supertank") || KeyL == TEXT("heavy_tank") || KeyL == TEXT("overlord")
                || NameL.Contains(TEXT("dreadnought")) || NameL.Contains(TEXT("super tank"))
                || NameL.Contains(TEXT("armata")) || NameL.Contains(TEXT("abramsx"));
            const bool bWantsSPGHowitzerHD =
                !bWantsDroneCarrierHD && !bWantsMLRSHD && !bWantsEWVehicleHD && !bWantsSuperTankHD
                && (ClsL == TEXT("arty") || KeyL == TEXT("arty")
                    || RawMeshKeyL.Contains(TEXT("paladin")) || RawMeshKeyL.Contains(TEXT("msta")) || RawMeshKeyL.Contains(TEXT("howitzer"))
                    || NameL.Contains(TEXT("paladin")) || NameL.Contains(TEXT("howitzer")) || NameL.Contains(TEXT("spg")));

            auto TryLoadWave6VehSplit = [&](const TCHAR* Stem, const FVector& PivotCm, bool bRadarSpin = false) -> bool
            {
                const FString HullP = FString::Printf(TEXT("/Game/Assets/Wave6_Turrets/%s_Hull"), Stem);
                const FString TurP  = FString::Printf(TEXT("/Game/Assets/Wave6_Turrets/%s_Turret"), Stem);
                UStaticMesh* HM = ResolveWave5Mesh(HullP);
                UStaticMesh* TM = ResolveWave5Mesh(TurP);
                if (HM && TM)
                {
                    SeenKeys.Add(HullP.ToLower());
                    SeenMeshes.Add(HM);
                    LoadedMeshes.Add(HM);
                    SplitHullMesh = HM;
                    SplitTurretMesh = TM;
                    bHasWave6SplitTurret = true;
                    Wave6TurretPivotLocalCm = PivotCm;
                    if (bRadarSpin) bSpinningRadarTurret = true;
                    return true;
                }
                return false;
            };

            if (bWantsTechnicalHD)
            {
                const FString TechHDPath(TEXT("/Game/Assets/Cycle3/SM_WW3_Unit_MilTechnical_HD"));
                if (UStaticMesh* TechHDMesh = ResolveWave5Mesh(TechHDPath))
                {
                    SeenKeys.Add(TechHDPath.ToLower());
                    SeenMeshes.Add(TechHDMesh);
                    LoadedMeshes.Add(TechHDMesh);
                    bResolvedCycle3TechnicalHD = true;
                }
            }
            else if (bWantsDozerHD)
            {
                const FString DozerHDPath(TEXT("/Game/Assets/Cycle3/SM_WW3_Unit_MilDozer_HD"));
                if (UStaticMesh* DozerHDMesh = ResolveWave5Mesh(DozerHDPath))
                {
                    SeenKeys.Add(DozerHDPath.ToLower());
                    SeenMeshes.Add(DozerHDMesh);
                    LoadedMeshes.Add(DozerHDMesh);
                    bResolvedCycle3DozerHD = true;
                }
            }
            else if (bWantsEWVehicleHD)
            {
                const FString EwHDPath(TEXT("/Game/Assets/Cycle8/SM_WW3_Unit_EW_Vehicle_HD"));
                if (UStaticMesh* EwHDMesh = ResolveWave5Mesh(EwHDPath))
                {
                    SeenKeys.Add(EwHDPath.ToLower());
                    SeenMeshes.Add(EwHDMesh);
                    LoadedMeshes.Add(EwHDMesh);
                    bResolvedCycle8EWVehicleHD = true;
                }
            }
            else if (bWantsRadarVehicleHD)
            {
                if (TryLoadWave6VehSplit(TEXT("SM_WW3_Unit_RadarSite_HD"), FVector(-72.0, -45.0, 650.0), true))
                {
                    bResolvedCycle4RadarSiteHD = true;
                }
                else
                {
                    const FString RadarHDPath(TEXT("/Game/Assets/Cycle4/SM_WW3_Unit_RadarSite_HD"));
                    if (UStaticMesh* RadarHDMesh = ResolveWave5Mesh(RadarHDPath))
                    {
                        SeenKeys.Add(RadarHDPath.ToLower());
                        SeenMeshes.Add(RadarHDMesh);
                        LoadedMeshes.Add(RadarHDMesh);
                        bResolvedCycle4RadarSiteHD = true;
                    }
                }
            }
            else if (bWantsDroneCarrierHD)
            {
                const FString LoadedDroneCarrierPath(TEXT("/Game/Assets/Wave7/SM_WW3_Unit_DroneCarrier_Loaded_HD"));
                if (UStaticMesh* LoadedCarrierMesh = ResolveWave5Mesh(LoadedDroneCarrierPath))
                {
                    SeenKeys.Add(LoadedDroneCarrierPath.ToLower());
                    SeenMeshes.Add(LoadedCarrierMesh);
                    LoadedMeshes.Add(LoadedCarrierMesh);
                    bResolvedCycle1DroneCarrierHD = true;
                }
                else
                {
                    const FString DroneCarrierHDPath(TEXT("/Game/Assets/Cycle1/SM_WW3_Unit_DroneCarrier_HD"));
                    if (UStaticMesh* DroneCarrierMesh = ResolveWave5Mesh(DroneCarrierHDPath))
                    {
                        SeenKeys.Add(DroneCarrierHDPath.ToLower());
                        SeenMeshes.Add(DroneCarrierMesh);
                        LoadedMeshes.Add(DroneCarrierMesh);
                        bResolvedCycle1DroneCarrierHD = true;
                    }
                    else
                    {
                        const FString MlrsFallbackPath(TEXT("/Game/Assets/Cycle4/SM_WW3_Unit_MLRS_HD"));
                        if (UStaticMesh* MlrsFallbackMesh = ResolveWave5Mesh(MlrsFallbackPath))
                        {
                            SeenKeys.Add(MlrsFallbackPath.ToLower());
                            SeenMeshes.Add(MlrsFallbackMesh);
                            LoadedMeshes.Add(MlrsFallbackMesh);
                            bResolvedCycle4MLRSHD = true;
                        }
                    }
                }
            }
            else if (bWantsMLRSHD)
            {
                if (TryLoadWave6VehSplit(TEXT("SM_WW3_Unit_MLRS_HD"), FVector(-205.0, 0.0, 118.6)))
                {
                    bResolvedCycle4MLRSHD = true;
                }
                else
                {
                    const FString MlrsHDPath(TEXT("/Game/Assets/Cycle4/SM_WW3_Unit_MLRS_HD"));
                    if (UStaticMesh* MlrsHDMesh = ResolveWave5Mesh(MlrsHDPath))
                    {
                        SeenKeys.Add(MlrsHDPath.ToLower());
                        SeenMeshes.Add(MlrsHDMesh);
                        LoadedMeshes.Add(MlrsHDMesh);
                        bResolvedCycle4MLRSHD = true;
                    }
                }
            }
            else if (bWantsSAMLauncherHD)
            {
                if (TryLoadWave6VehSplit(TEXT("SM_WW3_Unit_SAMLauncher_HD"), FVector(-175.0, 0.0, 126.57)))
                {
                    bResolvedCycle4SAMLauncherHD = true;
                }
                else
                {
                    const FString SamHDPath(TEXT("/Game/Assets/Cycle4/SM_WW3_Unit_SAMLauncher_HD"));
                    if (UStaticMesh* SamHDMesh = ResolveWave5Mesh(SamHDPath))
                    {
                        SeenKeys.Add(SamHDPath.ToLower());
                        SeenMeshes.Add(SamHDMesh);
                        LoadedMeshes.Add(SamHDMesh);
                        bResolvedCycle4SAMLauncherHD = true;
                    }
                    else if (Def.MeshKey.IsEmpty())
                    {
                        TryAddMeshKey(TEXT("/Game/Assets/BakedModels/sam/sam/StaticMeshes/sam"));
                    }
                }
            }
            else if (bWantsIFVHD)
            {
                if (TryLoadWave6VehSplit(TEXT("SM_WW3_Unit_IFV_HD"), FVector(-12.83, -8.0, 182.0)))
                {
                    bResolvedCycle5IFVHD = true;
                }
                else
                {
                    const FString IfvHDPath(TEXT("/Game/Assets/Cycle5/SM_WW3_Unit_IFV_HD"));
                    if (UStaticMesh* IfvHDMesh = ResolveWave5Mesh(IfvHDPath))
                    {
                        SeenKeys.Add(IfvHDPath.ToLower());
                        SeenMeshes.Add(IfvHDMesh);
                        LoadedMeshes.Add(IfvHDMesh);
                        bResolvedCycle5IFVHD = true;
                    }
                }
            }
            else if (bWantsHEMTTSupplyHD)
            {
                const FString HemttHDPath(TEXT("/Game/Assets/Cycle6/SM_WW3_Unit_HEMTT_Supply_HD"));
                if (UStaticMesh* HemttHDMesh = ResolveWave5Mesh(HemttHDPath))
                {
                    SeenKeys.Add(HemttHDPath.ToLower());
                    SeenMeshes.Add(HemttHDMesh);
                    LoadedMeshes.Add(HemttHDMesh);
                    bResolvedCycle6HEMTTSupplyHD = true;
                }
            }
            else if (bWantsSuperTankHD || bWantsMBTWestHD || bWantsMBTEastHD)
            {
                if (bWantsSuperTankHD)
                {
                    if (TryLoadWave6VehSplit(TEXT("SM_WW3_Unit_SuperTank_HD"), FVector(-126.5, 0.0, 150.0)))
                    {
                        bResolvedCycle8SuperTankHD = true;
                    }
                    else
                    {
                        const FString SuperTankHDPath(TEXT("/Game/Assets/Cycle8/SM_WW3_Unit_SuperTank_HD"));
                        if (UStaticMesh* SuperTankHDMesh = ResolveWave5Mesh(SuperTankHDPath))
                        {
                            SeenKeys.Add(SuperTankHDPath.ToLower());
                            SeenMeshes.Add(SuperTankHDMesh);
                            LoadedMeshes.Add(SuperTankHDMesh);
                            bResolvedCycle8SuperTankHD = true;
                        }
                    }
                }
                if (LoadedMeshes.Num() == 0 && bWantsMBTWestHD)
                {
                    if (TryLoadWave6VehSplit(TEXT("SM_WW3_Unit_MBT_West_HD"), FVector(-116.96, 0.0, 148.5)))
                    {
                        bResolvedCycle6MBTWestHD = true;
                    }
                    else
                    {
                        const FString MbtWestHDPath(TEXT("/Game/Assets/Cycle6/SM_WW3_Unit_MBT_West_HD"));
                        if (UStaticMesh* MbtWestHDMesh = ResolveWave5Mesh(MbtWestHDPath))
                        {
                            SeenKeys.Add(MbtWestHDPath.ToLower());
                            SeenMeshes.Add(MbtWestHDMesh);
                            LoadedMeshes.Add(MbtWestHDMesh);
                            bResolvedCycle6MBTWestHD = true;
                        }
                    }
                }
                if (LoadedMeshes.Num() == 0 && bWantsMBTEastHD)
                {
                    if (TryLoadWave6VehSplit(TEXT("SM_WW3_Unit_MBT_East_HD"), FVector(-74.5, 0.0, 136.0)))
                    {
                        bResolvedCycle6MBTEastHD = true;
                    }
                    else
                    {
                        const FString MbtEastHDPath(TEXT("/Game/Assets/Cycle6/SM_WW3_Unit_MBT_East_HD"));
                        if (UStaticMesh* MbtEastHDMesh = ResolveWave5Mesh(MbtEastHDPath))
                        {
                            SeenKeys.Add(MbtEastHDPath.ToLower());
                            SeenMeshes.Add(MbtEastHDMesh);
                            LoadedMeshes.Add(MbtEastHDMesh);
                            bResolvedCycle6MBTEastHD = true;
                        }
                    }
                }
            }
            else if (bWantsJLTVMRAPHD)
            {
                const FString JltvHDPath(TEXT("/Game/Assets/Cycle6/SM_WW3_Unit_JLTV_MRAP_HD"));
                if (UStaticMesh* JltvHDMesh = ResolveWave5Mesh(JltvHDPath))
                {
                    SeenKeys.Add(JltvHDPath.ToLower());
                    SeenMeshes.Add(JltvHDMesh);
                    LoadedMeshes.Add(JltvHDMesh);
                    bResolvedCycle6JLTVMRAPHD = true;
                }
            }
            else if (bWantsSPGHowitzerHD)
            {
                if (TryLoadWave6VehSplit(TEXT("SM_WW3_Unit_SPG_Howitzer_HD"), FVector(-240.58, 0.0, 150.0)))
                {
                    bResolvedCycle7SPGHowitzerHD = true;
                }
                else
                {
                    const FString SpgHDPath(TEXT("/Game/Assets/Cycle7/SM_WW3_Unit_SPG_Howitzer_HD"));
                    if (UStaticMesh* SpgHDMesh = ResolveWave5Mesh(SpgHDPath))
                    {
                        SeenKeys.Add(SpgHDPath.ToLower());
                        SeenMeshes.Add(SpgHDMesh);
                        LoadedMeshes.Add(SpgHDMesh);
                        bResolvedCycle7SPGHowitzerHD = true;
                    }
                }
            }

            bIsHeavySPGHowitzer = bResolvedCycle7SPGHowitzerHD || (bWantsSPGHowitzerHD && !IsRocketMLRSUnit());
            bHasApsSystem = bResolvedCycle8SuperTankHD || bWantsSuperTankHD
                || bResolvedCycle6MBTWestHD || bResolvedCycle6MBTEastHD
                || bWantsMBTWestHD || bWantsMBTEastHD;
            bIsEWVehicleUnit = bResolvedCycle8EWVehicleHD || bWantsEWVehicleHD;
        }
        // Cycle 4 HD Patrol Gunboats / Missile Boats, Cycle 5 HD Destroyers, Cycle 7 HD Submarines / Carriers & Cycle 8 HD Landing Craft (graceful fallback to Wave 5 / BakedModels)
        if (Def.Category == EWW3Category::Naval && LoadedMeshes.Num() == 0)
        {
            const bool bWantsLandingCraftHD =
                KeyL == TEXT("lander") || ClsL == TEXT("lander") || KeyL == TEXT("lcac")
                || NameL.Contains(TEXT("lander")) || NameL.Contains(TEXT("landing")) || NameL.Contains(TEXT("hover"));
            const bool bWantsSubmarineHD =
                !bWantsLandingCraftHD
                && (KeyL == TEXT("sub") || ClsL == TEXT("sub")
                    || RawMeshKeyL.Contains(TEXT("sub")) || NameL.Contains(TEXT("sub")));
            const bool bWantsCarrierHD =
                !bWantsLandingCraftHD
                && (Def.bAircraftCarrier
                    || KeyL == TEXT("carrier") || ClsL == TEXT("carrier")
                    || NameL.Contains(TEXT("carrier")));
            const bool bWantsMissileBoatHD =
                !bWantsLandingCraftHD && !bWantsSubmarineHD && !bWantsCarrierHD
                && (MeshShortL == TEXT("boat")
                    || RawMeshKeyL == TEXT("boat")
                    || KeyL == TEXT("boat")
                    || KeyL == TEXT("gunboat")
                    || KeyL == TEXT("corvette")
                    || KeyL == TEXT("fast"));
            const bool bWantsDestroyerHD =
                !Def.bAircraftCarrier
                && !bWantsLandingCraftHD
                && !bWantsSubmarineHD
                && !bWantsCarrierHD
                && KeyL != TEXT("lander")
                && KeyL != TEXT("sub")
                && (MeshShortL == TEXT("ship") || RawMeshKeyL == TEXT("ship")
                    || MeshShortL == TEXT("m_frg") || RawMeshKeyL.Contains(TEXT("m_frg"))
                    || MeshShortL == TEXT("m_frw") || RawMeshKeyL.Contains(TEXT("m_frw"))
                    || MeshShortL == TEXT("m_fre") || RawMeshKeyL.Contains(TEXT("m_fre"))
                    || KeyL == TEXT("ship") || KeyL == TEXT("frigate") || KeyL == TEXT("destroyer") || KeyL == TEXT("cruiser"));
            if (bWantsLandingCraftHD)
            {
                const FString LandingCraftHDPath(TEXT("/Game/Assets/Cycle8/SM_WW3_Unit_LandingCraft_HD"));
                if (UStaticMesh* LandingCraftHDMesh = ResolveWave5Mesh(LandingCraftHDPath))
                {
                    SeenKeys.Add(LandingCraftHDPath.ToLower());
                    SeenMeshes.Add(LandingCraftHDMesh);
                    LoadedMeshes.Add(LandingCraftHDMesh);
                    bResolvedCycle8LandingCraftHD = true;
                }
            }
            else if (bWantsMissileBoatHD)
            {
                const FString BoatHDPath(TEXT("/Game/Assets/Cycle4/SM_WW3_Unit_MissileBoat_HD"));
                if (UStaticMesh* BoatHDMesh = ResolveWave5Mesh(BoatHDPath))
                {
                    SeenKeys.Add(BoatHDPath.ToLower());
                    SeenMeshes.Add(BoatHDMesh);
                    LoadedMeshes.Add(BoatHDMesh);
                    bResolvedCycle4MissileBoatHD = true;
                }
            }
            else if (bWantsDestroyerHD)
            {
                const FString DestroyerHDPath(TEXT("/Game/Assets/Cycle5/SM_WW3_Unit_Destroyer_HD"));
                if (UStaticMesh* DestroyerHDMesh = ResolveWave5Mesh(DestroyerHDPath))
                {
                    SeenKeys.Add(DestroyerHDPath.ToLower());
                    SeenMeshes.Add(DestroyerHDMesh);
                    LoadedMeshes.Add(DestroyerHDMesh);
                    bResolvedCycle5DestroyerHD = true;
                }
            }
            else if (bWantsSubmarineHD)
            {
                const FString SubHDPath(TEXT("/Game/Assets/Cycle7/SM_WW3_Unit_Submarine_HD"));
                if (UStaticMesh* SubHDMesh = ResolveWave5Mesh(SubHDPath))
                {
                    SeenKeys.Add(SubHDPath.ToLower());
                    SeenMeshes.Add(SubHDMesh);
                    LoadedMeshes.Add(SubHDMesh);
                    bResolvedCycle7SubmarineHD = true;
                }
            }
            else if (bWantsCarrierHD)
            {
                const FString CarrierHDPath(TEXT("/Game/Assets/Cycle7/SM_WW3_Unit_Carrier_HD"));
                if (UStaticMesh* CarrierHDMesh = ResolveWave5Mesh(CarrierHDPath))
                {
                    SeenKeys.Add(CarrierHDPath.ToLower());
                    SeenMeshes.Add(CarrierHDMesh);
                    LoadedMeshes.Add(CarrierHDMesh);
                    bResolvedCycle7CarrierHD = true;
                }
            }
        }
        // Wave 5 Broken Unit Replacements (Vehicles, Naval, Aircraft): prefer realistic replacement meshes over legacy toontank/m_cbat/m_spb/m_frw/m_subm/m_sube/technical
        if (Def.Category != EWW3Category::Building && Def.Category != EWW3Category::Infantry && LoadedMeshes.Num() == 0)
        {
            const FString RawUnitMeshKey = !Def.MeshKey.IsEmpty()
                ? Def.MeshKey
                : (Def.SubMeshKeys.Num() > 0 ? Def.SubMeshKeys[0] : FString());
            const FString ReplacementPath = FWW3FactionVisualRegistry::ResolveUnitReplacementMeshPath(RawUnitMeshKey, FactionKey, Def.Key);
            if (!ReplacementPath.IsEmpty())
            {
                if (UStaticMesh* RepMesh = ResolveWave5Mesh(ReplacementPath))
                {
                    SeenKeys.Add(ReplacementPath.ToLower());
                    SeenMeshes.Add(RepMesh);
                    LoadedMeshes.Add(RepMesh);
                }
            }
        }

        // Probe split hull/turret assets for ground vehicles (/Game/Assets/Turrets/<MeshShortName>_hull & _turret) when no Wave 5 replacement overrode the hull
        if (Def.Category == EWW3Category::Vehicle && LoadedMeshes.Num() == 0)
        {
            FString RawKey = !Def.MeshKey.IsEmpty()
                ? Def.MeshKey
                : (Def.SubMeshKeys.Num() > 0 ? Def.SubMeshKeys[0] : Def.Key.ToString());
            RawKey = RawKey.TrimStartAndEnd();
            FString ShortName = FPackageName::GetShortName(RawKey);
            int32 DotIdx = INDEX_NONE;
            if (ShortName.FindChar(TEXT('.'), DotIdx))
            {
                ShortName = ShortName.Left(DotIdx);
            }
            if (!ShortName.IsEmpty())
            {
                const FString HullCandidates[] = {
                    FString::Printf(TEXT("/Game/Assets/Turrets/%s_hull"), *ShortName),
                    FString::Printf(TEXT("/Game/Assets/Turrets/%s_hull/StaticMeshes/%s_hull"), *ShortName, *ShortName),
                    FString::Printf(TEXT("/Game/Assets/Turrets/StaticMeshes/%s_hull"), *ShortName)
                };
                const FString TurretCandidates[] = {
                    FString::Printf(TEXT("/Game/Assets/Turrets/%s_turret"), *ShortName),
                    FString::Printf(TEXT("/Game/Assets/Turrets/%s_turret/StaticMeshes/%s_turret"), *ShortName, *ShortName),
                    FString::Printf(TEXT("/Game/Assets/Turrets/StaticMeshes/%s_turret"), *ShortName)
                };
                for (const FString& HC : HullCandidates)
                {
                    if ((SplitHullMesh = GM->ResolveMesh(HC, NAME_None)) != nullptr) break;
                }
                for (const FString& TC : TurretCandidates)
                {
                    if ((SplitTurretMesh = GM->ResolveMesh(TC, NAME_None)) != nullptr) break;
                }
                if (SplitHullMesh && SplitTurretMesh)
                {
                    LoadedMeshes.Add(SplitHullMesh);
                }
                else
                {
                    SplitHullMesh = nullptr;
                    SplitTurretMesh = nullptr;
                }
            }
        }

        // CoH3 Infantry:
        // - Bloc Leaders resolve Cycle-9 HD SM_WW3_Leader_{West,East,Axis,Pac}_HD FIRST (graceful fallback to Cycle-1 SM_WW3_Leader_* -> SM_WW3_Inf_Commander);
        // - All non-hero Infantry squads prefer Cycle-10 HD anatomic soldier models (/Game/Assets/Cycle10/SM_WW3_Inf_*_HD) FIRST
        //   (graceful fallback to articulated GSoldierPoseCache sol_w/e/m or Wave-5 SM_WW3_Inf_* silhouettes when absent)!
        if (Def.Category == EWW3Category::Infantry)
        {
            const bool bIsHeroLeader = (Def.Key == TEXT("hero") || Def.Key == TEXT("cleric") || Def.Cls == TEXT("hero") || Def.bLeader || Def.bForceCommander);
            EWW3InfantryRole InfRole = FWW3FactionVisualRegistry::ResolveInfantryRole(Def.Key, Def.Cls, Def.bLeader, Def.bForceCommander);
            if (KeyL == TEXT("spy") || Def.bSpy)
            {
                // Spies / infiltrators use standing SpecOps/Rifle silhouette — NEVER crouching ghillie sniper!
                InfRole = EWW3InfantryRole::Rifleman;
            }

            auto TryLoadBlocLeaderMesh = [&]() -> bool
            {
                if (!bIsHeroLeader && InfRole != EWW3InfantryRole::Commander) return false;
                // Wave 5 Track 3: Probe per-nation real-figure leader mesh FIRST for all 22 nations!
                const FString FactionCode = FactionKey.ToString().ToUpper();
                if (!FactionCode.IsEmpty())
                {
                    const FString NationLeaderPath = FString::Printf(TEXT("/Game/Assets/Leaders/SM_WW3_Leader_%s"), *FactionCode);
                    if (UStaticMesh* NationLeaderMesh = ResolveWave5Mesh(NationLeaderPath))
                    {
                        SoldierArchetypeKey = NAME_None;
                        SeenKeys.Add(NationLeaderPath.ToLower());
                        SeenMeshes.Add(NationLeaderMesh);
                        LoadedMeshes.Add(NationLeaderMesh);
                        bResolvedNationLeaderHD = true;
                        bResolvedCycle9LeaderHD = true;
                        return true;
                    }
                }
                const EWW3VisualBloc Bloc = FWW3FactionVisualRegistry::ResolveBloc(FactionKey);
                const TCHAR* BlocFolder = FWW3FactionVisualRegistry::GetBlocFolder(Bloc);
                const FString LeaderHDPath = FString::Printf(TEXT("/Game/Assets/Cycle9/SM_WW3_Leader_%s_HD"), BlocFolder);
                if (UStaticMesh* LeaderHDMesh = ResolveWave5Mesh(LeaderHDPath))
                {
                    SoldierArchetypeKey = NAME_None;
                    SeenKeys.Add(LeaderHDPath.ToLower());
                    SeenMeshes.Add(LeaderHDMesh);
                    LoadedMeshes.Add(LeaderHDMesh);
                    bResolvedCycle9LeaderHD = true;
                    return true;
                }
                const FString LeaderPath = FString::Printf(TEXT("/Game/Assets/Cycle1/SM_WW3_Leader_%s"), BlocFolder);
                if (UStaticMesh* LeaderMesh = ResolveWave5Mesh(LeaderPath))
                {
                    SoldierArchetypeKey = NAME_None;
                    SeenKeys.Add(LeaderPath.ToLower());
                    SeenMeshes.Add(LeaderMesh);
                    LoadedMeshes.Add(LeaderMesh);
                    return true;
                }
                return false;
            };

            auto TryLoadCycle10InfantryHD = [&]() -> bool
            {
                const bool bIsSpyUnit = (KeyL == TEXT("spy") || Def.bSpy);
                const bool bWantsATGM = !bIsSpyUnit && (
                    KeyL == TEXT("at") || KeyL == TEXT("atgm") || KeyL == TEXT("rpg") || KeyL == TEXT("javelin") || ClsL == TEXT("at"));
                const bool bWantsSniper = !bIsSpyUnit && !bWantsATGM && (
                    KeyL == TEXT("sniper") || KeyL == TEXT("scout") || KeyL == TEXT("recon") || ClsL == TEXT("sniper"));
                const bool bWantsSpecOps = !bWantsATGM && !bWantsSniper && (
                    bIsSpyUnit
                    || KeyL == TEXT("specops") || KeyL == TEXT("commando") || KeyL == TEXT("raider") || KeyL == TEXT("ranger")
                    || KeyL == TEXT("sf")
                    || NameL.Contains(TEXT("commando")) || NameL.Contains(TEXT("spec")) || NameL.Contains(TEXT("raider"))
                    || NameL.Contains(TEXT("ranger")) || NameL.Contains(TEXT("seal")) || NameL.Contains(TEXT("spetsnaz")));
                const bool bWantsMedic = !bWantsATGM && !bWantsSniper && !bWantsSpecOps && (
                    KeyL == TEXT("medic") || KeyL == TEXT("eng") || KeyL == TEXT("sapper") || ClsL == TEXT("eng")
                    || NameL.Contains(TEXT("medic")) || NameL.Contains(TEXT("eng")));

                const TCHAR* Cycle10Path = TEXT("/Game/Assets/Cycle10/SM_WW3_Inf_Rifle_HD");
                if (bWantsATGM)         Cycle10Path = TEXT("/Game/Assets/Cycle10/SM_WW3_Inf_ATGM_HD");
                else if (bWantsSniper)  Cycle10Path = TEXT("/Game/Assets/Cycle10/SM_WW3_Inf_Sniper_HD");
                else if (bWantsSpecOps) Cycle10Path = TEXT("/Game/Assets/Cycle10/SM_WW3_Inf_SpecOps_HD");
                else if (bWantsMedic)   Cycle10Path = TEXT("/Game/Assets/Cycle10/SM_WW3_Inf_Medic_HD");

                FString Cycle10PathStr(Cycle10Path);
                UStaticMesh* Cycle10Mesh = ResolveWave5Mesh(Cycle10PathStr);
                if (!Cycle10Mesh && bWantsSpecOps)
                {
                    Cycle10PathStr = TEXT("/Game/Assets/Cycle10/SM_WW3_Inf_Rifle_HD");
                    Cycle10Mesh = ResolveWave5Mesh(Cycle10PathStr);
                }
                if (Cycle10Mesh)
                {
                    SoldierArchetypeKey = NAME_None;
                    SeenKeys.Add(Cycle10PathStr.ToLower());
                    SeenMeshes.Add(Cycle10Mesh);
                    LoadedMeshes.Add(Cycle10Mesh);
                    bResolvedCycle10InfantryHD = true;
                    bResolvedCycle10SniperHD = bWantsSniper;
                    return true;
                }
                return false;
            };

            auto TryLoadArticulatedSoldier = [&]() -> bool
            {
                const FString ProbeStr = (Def.MeshKey + TEXT(" ") + (Def.SubMeshKeys.Num() > 0 ? Def.SubMeshKeys[0] : FString())).ToLower();
                FName CandidateArch = NAME_None;
                if (ProbeStr.Contains(TEXT("sol_w")))      CandidateArch = FName(TEXT("sol_w"));
                else if (ProbeStr.Contains(TEXT("sol_e"))) CandidateArch = FName(TEXT("sol_e"));
                else if (ProbeStr.Contains(TEXT("sol_m"))) CandidateArch = FName(TEXT("sol_m"));
                else
                {
                    const FString FK = FactionKey.ToString().ToUpper();
                    const bool bWest = (FK == TEXT("US") || FK == TEXT("GB") || FK == TEXT("FR") || FK == TEXT("DE") || FK == TEXT("IL") || FK == TEXT("UA") || FK == TEXT("JP") || FK == TEXT("KR") || FK == TEXT("SA") || FK == TEXT("AE"));
                    const bool bEast = (FK == TEXT("RU") || FK == TEXT("CN") || FK == TEXT("KP") || FK == TEXT("IN") || FK == TEXT("PK"));
                    CandidateArch = bWest ? FName(TEXT("sol_w")) : (bEast ? FName(TEXT("sol_e")) : FName(TEXT("sol_m")));
                }

                if (const FSoldierPoseSet* PoseSet = GSoldierPoseCache.GetOrResolve(GM, CandidateArch, Def.MeshKey))
                {
                    if (PoseSet->bHasArticulatedIdle)
                    {
                        if (UStaticMesh* IdleM = PoseSet->IdleMesh.Get())
                        {
                            SoldierArchetypeKey = CandidateArch;
                            SeenMeshes.Add(IdleM);
                            LoadedMeshes.Add(IdleM);
                            return true;
                        }
                    }
                }
                return false;
            };

            auto TryLoadRoleMesh = [&](EWW3InfantryRole RoleToLoad) -> bool
            {
                const FString RoleMeshPath = FWW3FactionVisualRegistry::ResolveInfantryRoleMeshPath(RoleToLoad);
                if (UStaticMesh* RoleMesh = ResolveWave5Mesh(RoleMeshPath))
                {
                    SoldierArchetypeKey = NAME_None;
                    SeenKeys.Add(RoleMeshPath.ToLower());
                    SeenMeshes.Add(RoleMesh);
                    LoadedMeshes.Add(RoleMesh);
                    return true;
                }
                return false;
            };

            if (bIsHeroLeader || InfRole == EWW3InfantryRole::Commander)
            {
                if (!TryLoadBlocLeaderMesh())
                {
                    if (!TryLoadRoleMesh(EWW3InfantryRole::Commander))
                    {
                        TryLoadArticulatedSoldier();
                    }
                }
            }
            else if (!TryLoadCycle10InfantryHD())
            {
                if (InfRole == EWW3InfantryRole::Rifleman)
                {
                    if (!TryLoadArticulatedSoldier())
                    {
                        TryLoadRoleMesh(EWW3InfantryRole::Rifleman);
                    }
                }
                else
                {
                    if (!TryLoadRoleMesh(InfRole))
                    {
                        if (!TryLoadArticulatedSoldier())
                        {
                            TryLoadRoleMesh(EWW3InfantryRole::Rifleman);
                        }
                    }
                }
            }
        }

        if (LoadedMeshes.Num() == 0 && !Def.MeshKey.IsEmpty())
        {
            TryAddMeshKey(Def.MeshKey);
        }
        if (LoadedMeshes.Num() == 0 && Def.SubMeshKeys.Num() > 0)
        {
            for (const FString& MK : Def.SubMeshKeys)
            {
                TryAddMeshKey(MK);
            }
        }
        if (LoadedMeshes.Num() == 0)
        {
            const FString RegistryReplacement = FWW3FactionVisualRegistry::ResolveUnitReplacementMeshPath(Def.MeshKey, FactionKey, Def.Key);
            if (!RegistryReplacement.IsEmpty())
            {
                TryAddMeshKey(RegistryReplacement);
            }
        }
        if (LoadedMeshes.Num() == 0)
        {
            FString SafeMesh = TEXT("/Game/Assets/BakedModels/tank/tank/StaticMeshes/tank");
            if (Def.Category == EWW3Category::Infantry)      SafeMesh = FWW3FactionVisualRegistry::ResolveInfantryRoleMeshPath(EWW3InfantryRole::Rifleman);
            else if (Def.Category == EWW3Category::Building) SafeMesh = TEXT("/Game/Assets/BakedModels/b_barr/b_barr/StaticMeshes/b_barr");
            else if (Def.Category == EWW3Category::Aircraft) SafeMesh = TEXT("/Game/Assets/BakedModels/jet/jet/StaticMeshes/jet");
            else if (Def.Category == EWW3Category::Naval)    SafeMesh = TEXT("/Game/Assets/BakedModels/boat/boat/StaticMeshes/boat");
            TryAddMeshKey(SafeMesh);
        }
    }

    FBox CombinedBox(ForceInit);
    for (UStaticMesh* M : LoadedMeshes)
    {
        if (M) CombinedBox += M->GetBounds().GetBox();
    }
    if (!CombinedBox.IsValid)
    {
        CombinedBox = FBox(FVector(-50.f, -50.f, 0.f), FVector(50.f, 50.f, 100.f));
    }

    const FVector BoxSize = CombinedBox.GetSize();
    const FVector BoxCenter = CombinedBox.GetCenter();
    const float MaxHoriz = FMath::Max3<float>((float)BoxSize.X, (float)BoxSize.Y, 1.f);
    const float HeightZ  = FMath::Max<float>((float)BoxSize.Z, 1.f);

    const bool bAuthoredMap = (GM && GM->bIsAuthoredMap);
    const FString ScaleKeyL = Def.Key.ToString().ToLower();
    const float AuthoredInfScale = bAuthoredMap ? (IsHeroUnit() ? 0.87f : 0.84f) : 1.0f;
    const float ShahedAuthoredScale = bAuthoredMap ? 0.88f : 1.0f;

    float TargetDim = 200.f;
    bool bScaleByHeight = false;
    switch (Def.Category)
    {
        case EWW3Category::Infantry:
            // Authoritative CoH metric scale: 178 cm legacy / 182 cm Cycle 10 HD standing (~152 cm authored matching skeletal 0.84x!),
            // 148 cm Cycle 10 HD kneeling sniper, 195 cm Cycle 9 HD Bloc Leader (~170 cm authored)
            TargetDim = bResolvedCycle9LeaderHD
                ? 195.f
                : (bResolvedCycle10SniperHD
                    ? 148.f
                    : (bResolvedCycle10InfantryHD
                        ? 182.f
                        : (Def.IsForceCommanderUnit() ? 195.f : FWW3ScaleTable::InfantryHeightCm)));
            TargetDim *= AuthoredInfScale;
            bScaleByHeight = true;
            VisualRadius = Def.IsSingleModelInfantry() ? (bResolvedCycle9LeaderHD ? 92.f : 78.f) : 128.f;
            VisualHeight = TargetDim + 28.f;
            break;
        case EWW3Category::Vehicle:
            TargetDim = FWW3ScaleTable::ResolveVehicleSizeCm(Def.Key, Def.Cls, Def.Radius);
            if (bResolvedCycle3TechnicalHD)
            {
                TargetDim = bAuthoredMap ? 450.f : 510.f; // Armed technical (~450 cm authored)
            }
            else if (bResolvedCycle3DozerHD)
            {
                TargetDim = bAuthoredMap ? 480.f : 540.f; // Armored dozer (~480 cm authored)
            }
            else if (bResolvedCycle1DroneCarrierHD)
            {
                TargetDim = bAuthoredMap ? 680.f : 780.f; // Dedicated 8x8 Shahed Drone Carrier (~680 cm authored / 780 cm base)
            }
            else if (bResolvedCycle4MLRSHD)
            {
                TargetDim = bAuthoredMap ? 690.f : 760.f; // Heavy MLRS rocket launcher (~690 cm authored)
            }
            else if (bResolvedCycle4SAMLauncherHD)
            {
                TargetDim = bAuthoredMap ? 620.f : 700.f; // Mobile SAM/AA launcher (~620 cm authored)
            }
            else if (bResolvedCycle4RadarSiteHD)
            {
                TargetDim = bAuthoredMap ? 590.f : 640.f; // Counter-battery radar vehicle (~590 cm authored)
            }
            else if (bResolvedCycle5IFVHD)
            {
                TargetDim = bAuthoredMap ? 585.f : 680.f; // Tracked IFV/APC (~585 cm authored, matching Bradley/BMP1)
            }
            else if (bResolvedCycle6MBTWestHD)
            {
                TargetDim = bAuthoredMap ? 755.f : 760.f; // Western/Pacific MBT (~755 cm authored, matching CoH Abrams 762 cm!)
            }
            else if (bResolvedCycle6MBTEastHD)
            {
                TargetDim = bAuthoredMap ? 740.f : 740.f; // Eastern/Axis MBT (~740 cm authored, matching CoH T-72A 743 cm!)
            }
            else if (bResolvedCycle6JLTVMRAPHD)
            {
                TargetDim = bAuthoredMap ? 475.f : 540.f; // JLTV / MRAP & compact ATGM carrier (~475 cm authored)
            }
            else if (bResolvedCycle6HEMTTSupplyHD)
            {
                TargetDim = bAuthoredMap ? 610.f : 670.f; // 8x8 HEMTT supply truck (~610 cm authored)
            }
            else if (bResolvedCycle7SPGHowitzerHD)
            {
                TargetDim = bAuthoredMap ? 730.f : 780.f; // 155mm tracked SPG Howitzer (~730 cm authored)
            }
            else if (bResolvedCycle8EWVehicleHD)
            {
                TargetDim = bAuthoredMap ? 600.f : 650.f; // Electronic Warfare / Jammer vehicle (~600 cm authored)
            }
            else if (bResolvedCycle8SuperTankHD)
            {
                TargetDim = bAuthoredMap ? 890.f : 940.f; // Tier-3 Super-Tank / Overlord (~890 cm authored, ~1.17x Abrams!)
            }
            VisualRadius = TargetDim * 0.54f;
            VisualHeight = FMath::Clamp(TargetDim * 0.42f, 165.f, 380.f);
            break;
        case EWW3Category::Aircraft:
            TargetDim = FWW3ScaleTable::ResolveAircraftSizeCm(Def.Key);
            if (bResolvedCycle8AirliftHD)
            {
                TargetDim = 1440.f; // Fixed-wing strategic airlift (C-17 / A400M / Y-20 / Il-76 ~1440 cm)
            }
            else if (bResolvedCycle7HeavyBomberHD)
            {
                TargetDim = (ScaleKeyL == TEXT("ac130")) ? 1380.f : 1480.f; // AC-130 gunship 1380 cm / Strategic bomber 1480 cm
            }
            else if (bResolvedCycle5StealthJetHD)
            {
                TargetDim = 1250.f; // Supersonic stealth fighter (~1250 cm)
            }
            else if (IsHeliAircraft())
            {
                if (ScaleKeyL == TEXT("airlift"))
                {
                    TargetDim = 980.f;  // Transport helicopter (UH-60 / Mi-8 / NH90 ~980 cm)
                }
                else if (ScaleKeyL == TEXT("heavylift"))
                {
                    TargetDim = 1120.f; // Heavy-lift helicopter (CH-47 / Mi-26 / CH-53K ~1120 cm)
                }
                else
                {
                    TargetDim = 1150.f; // Attack gunship (~1150 cm)
                }
            }
            else if (IsDroneAircraft())
            {
                if (IsFPVDrone())
                {
                    TargetDim = 85.f;  // Compact tactical FPV quadrotor (~85 cm)
                }
                else if (IsSuicideDrone())
                {
                    TargetDim = 215.f * ShahedAuthoredScale; // Compact ~2.0-2.15m Shahed-136 (~28% of Abrams tank length!)
                }
                else
                {
                    TargetDim = 430.f; // Medium MALE UCAV (Reaper / TB2 / Orion / Gaza ~430 cm, ~55% of MBT!)
                }
            }
            VisualRadius = FMath::Max(IsFPVDrone() ? 45.f : 65.f, TargetDim * 0.50f);
            VisualHeight = FMath::Clamp(TargetDim * 0.24f, 38.f, 340.f);
            break;
        case EWW3Category::Naval:
            TargetDim = FWW3ScaleTable::ResolveNavalSizeCm(Def.Key);
            if (bResolvedCycle8LandingCraftHD)
            {
                TargetDim = 1380.f; // Amphibious landing craft / hovercraft (~1380 cm)
            }
            else if (bResolvedCycle4MissileBoatHD || ScaleKeyL == TEXT("boat") || ScaleKeyL == TEXT("fast"))
            {
                TargetDim = 950.f;  // Compact patrol / fast swarm boat (~950 cm)
            }
            else if (bResolvedCycle5DestroyerHD)
            {
                TargetDim = 2300.f; // Guided-missile destroyer (~2300 cm)
            }
            else if (bResolvedCycle7SubmarineHD)
            {
                TargetDim = 1550.f; // Attack/ballistic submarine (~1550 cm)
            }
            else if (bResolvedCycle7CarrierHD)
            {
                TargetDim = 3100.f; // Nuclear supercarrier (~3100 cm, clearly dwarfs destroyers!)
            }
            VisualRadius = TargetDim * 0.50f;
            VisualHeight = FMath::Clamp(TargetDim * 0.24f, 220.f, 640.f);
            break;
        case EWW3Category::Building:
        default:
            // True CoH 2.1x-3.2x MBT building proportions (Barracks 1580, Fort 1750, WarFactory 2080, HQ 2360, Airfield 3200, Shipyard 2650)
            TargetDim = FWW3ScaleTable::ResolveBuildingSizeCm(Def.Key, Def.Footprint);
            if (bResolvedCycle9AutocannonBunkerHD)
            {
                TargetDim = 540.f; // Cycle 9 HD reinforced autocannon pillbox/bunker (~540 cm)
            }
            else if (bResolvedCycle9MissileBatteryHD)
            {
                TargetDim = 600.f; // Cycle 9 HD stationary SAM/AA missile battery (~600 cm)
            }
            VisualRadius = TargetDim * 0.54f;
            VisualHeight = FMath::Clamp(TargetDim * 0.52f, 380.f, 1180.f);
            break;
    }

    float UniformScale = bResolvedCohVehicle
        ? 1.0f
        : (bResolvedAuthoredDesertBuilding
            ? AuthoredBuildingScale
            : FMath::Clamp(TargetDim / (bScaleByHeight ? HeightZ : MaxHoriz), 0.00001f, 250.f));

    // Auto-bounds physical scale guard for all non-building units:
    // normalizes BOTH giant (> max, e.g. m_oplot 893,666cm / m_f18 238,309cm / m_hilux 47,489cm)
    // AND tiny (< min, e.g. m_mi24 25.6cm / m_jd550 72.2cm / m_abrams 104.3cm) final world extents cleanly!
    if (!bResolvedCohVehicle && Def.Category != EWW3Category::Building && LoadedMeshes.Num() > 0 && LoadedMeshes[0])
    {
        const FVector PrimaryExt = LoadedMeshes[0]->GetBounds().BoxExtent;
        const float RawMaxXY = FMath::Max<float>(static_cast<float>(PrimaryExt.X), static_cast<float>(PrimaryExt.Y)) * 2.0f;
        const float RawH     = static_cast<float>(PrimaryExt.Z) * 2.0f;
        const FString UKL = Def.Key.ToString().ToLower();
        const FString CKL = Def.Cls.ToString().ToLower();
        const FString MKL = Def.MeshKey.ToLower();

        float SafeMinXY = 380.f;
        float SafeMaxXY = 950.f;
        float SafeMinH  = 0.f;
        float SafeMaxH  = 520.f;
        if (Def.Category == EWW3Category::Infantry)
        {
            SafeMinXY = 0.f;
            SafeMaxXY = 260.f * AuthoredInfScale;
            SafeMinH  = (bResolvedCycle9LeaderHD ? 185.f : (bResolvedCycle10SniperHD ? 138.f : 155.f)) * AuthoredInfScale;
            SafeMaxH  = (bResolvedCycle9LeaderHD ? 215.f : 225.f) * AuthoredInfScale;
        }
        else if (Def.Category == EWW3Category::Vehicle)
        {
            const bool bAnyCycle6Or7VehHD = bResolvedCycle1DroneCarrierHD
                || bResolvedCycle6MBTWestHD || bResolvedCycle6MBTEastHD
                || bResolvedCycle6JLTVMRAPHD || bResolvedCycle6HEMTTSupplyHD
                || bResolvedCycle7SPGHowitzerHD
                || bResolvedCycle8EWVehicleHD || bResolvedCycle8SuperTankHD;
            const bool bNamedMBT = !bResolvedCycle3TechnicalHD && !bResolvedCycle3DozerHD
                && !bResolvedCycle4SAMLauncherHD && !bResolvedCycle4MLRSHD && !bResolvedCycle4RadarSiteHD
                && !bResolvedCycle5IFVHD && !bAnyCycle6Or7VehHD && (
                MKL.Contains(TEXT("m_oplot")) || MKL.Contains(TEXT("m_kf51"))
                || MKL.Contains(TEXT("m_abrams")) || MKL.Contains(TEXT("m_t90"))
                || UKL == TEXT("tank") || UKL == TEXT("mbt") || CKL == TEXT("tank"));
            const bool bIsArtyOrAA = bResolvedCycle4SAMLauncherHD || bResolvedCycle4MLRSHD || bResolvedCycle4RadarSiteHD
                || MKL.Contains(TEXT("m_msta")) || MKL.Contains(TEXT("m_ozelot"))
                || UKL.Contains(TEXT("arty")) || UKL == TEXT("mlrs") || UKL == TEXT("mortar")
                || UKL == TEXT("aa") || UKL == TEXT("sam") || UKL == TEXT("dsam")
                || UKL == TEXT("idome") || CKL == TEXT("arty") || CKL == TEXT("mlrs");
            const bool bIsLightOrAPC = !bNamedMBT && !bIsArtyOrAA && !bResolvedCycle5IFVHD && !bAnyCycle6Or7VehHD && (
                bResolvedCycle3TechnicalHD || bResolvedCycle3DozerHD
                || MKL.Contains(TEXT("m_hilux")) || MKL.Contains(TEXT("m_jd550"))
                || UKL == TEXT("jeep") || UKL == TEXT("apc") || UKL == TEXT("ifv") || UKL == TEXT("dozer")
                || UKL == TEXT("harv") || UKL == TEXT("ammot") || UKL == TEXT("atgm") || UKL == TEXT("recon")
                || UKL.Contains(TEXT("hilux")) || UKL.Contains(TEXT("technical")) || CKL == TEXT("jeep"));

            if (bResolvedCycle3TechnicalHD)         { SafeMinXY = bAuthoredMap ? 400.f : 440.f; SafeMaxXY = bAuthoredMap ? 500.f : 560.f; SafeMaxH = 340.f; }
            else if (bResolvedCycle3DozerHD)        { SafeMinXY = bAuthoredMap ? 430.f : 480.f; SafeMaxXY = bAuthoredMap ? 530.f : 600.f; SafeMaxH = 360.f; }
            else if (bResolvedCycle1DroneCarrierHD) { SafeMinXY = bAuthoredMap ? 620.f : 710.f; SafeMaxXY = bAuthoredMap ? 740.f : 840.f; SafeMaxH = 440.f; }
            else if (bResolvedCycle4MLRSHD)         { SafeMinXY = bAuthoredMap ? 630.f : 690.f; SafeMaxXY = bAuthoredMap ? 750.f : 830.f; SafeMaxH = 440.f; }
            else if (bResolvedCycle4SAMLauncherHD)  { SafeMinXY = bAuthoredMap ? 560.f : 630.f; SafeMaxXY = bAuthoredMap ? 680.f : 770.f; SafeMaxH = 440.f; }
            else if (bResolvedCycle4RadarSiteHD)    { SafeMinXY = bAuthoredMap ? 530.f : 580.f; SafeMaxXY = bAuthoredMap ? 650.f : 720.f; SafeMaxH = 440.f; }
            else if (bResolvedCycle5IFVHD)          { SafeMinXY = bAuthoredMap ? 530.f : 610.f; SafeMaxXY = bAuthoredMap ? 640.f : 740.f; SafeMaxH = 380.f; }
            else if (bResolvedCycle6MBTWestHD)      { SafeMinXY = 690.f; SafeMaxXY = 820.f; SafeMaxH = 380.f; }
            else if (bResolvedCycle6MBTEastHD)      { SafeMinXY = 680.f; SafeMaxXY = 800.f; SafeMaxH = 380.f; }
            else if (bResolvedCycle6JLTVMRAPHD)     { SafeMinXY = bAuthoredMap ? 430.f : 480.f; SafeMaxXY = bAuthoredMap ? 530.f : 600.f; SafeMaxH = 360.f; }
            else if (bResolvedCycle6HEMTTSupplyHD)  { SafeMinXY = bAuthoredMap ? 550.f : 600.f; SafeMaxXY = bAuthoredMap ? 670.f : 740.f; SafeMaxH = 420.f; }
            else if (bResolvedCycle7SPGHowitzerHD)  { SafeMinXY = bAuthoredMap ? 670.f : 710.f; SafeMaxXY = bAuthoredMap ? 800.f : 860.f; SafeMaxH = 440.f; }
            else if (bResolvedCycle8EWVehicleHD)    { SafeMinXY = bAuthoredMap ? 540.f : 580.f; SafeMaxXY = bAuthoredMap ? 660.f : 740.f; SafeMaxH = 420.f; }
            else if (bResolvedCycle8SuperTankHD)    { SafeMinXY = bAuthoredMap ? 830.f : 860.f; SafeMaxXY = bAuthoredMap ? 960.f : 1020.f; SafeMaxH = 440.f; }
            else if (bIsLightOrAPC)                 { SafeMinXY = 380.f; SafeMaxXY = 650.f; SafeMaxH = 380.f; }
            else if (bIsArtyOrAA)                   { SafeMinXY = 540.f; SafeMaxXY = 920.f; SafeMaxH = 460.f; }
            else if (bNamedMBT)                     { SafeMinXY = 660.f; SafeMaxXY = 800.f; SafeMaxH = 380.f; }
            else                                    { SafeMinXY = 420.f; SafeMaxXY = 900.f; SafeMaxH = 440.f; }
        }
        else if (Def.Category == EWW3Category::Aircraft)
        {
            if (bResolvedCycle8AirliftHD)
            {
                SafeMinXY = 1280.f;
                SafeMaxXY = 1580.f;
                SafeMaxH  = 520.f;
            }
            else if (bResolvedCycle7HeavyBomberHD)
            {
                SafeMinXY = 1240.f;
                SafeMaxXY = 1620.f;
                SafeMaxH  = 520.f;
            }
            else if (IsDroneAircraft())
            {
                if (IsFPVDrone())
                {
                    SafeMinXY = 68.f;
                    SafeMaxXY = 105.f;
                    SafeMaxH  = 55.f;
                }
                else if (IsSuicideDrone())
                {
                    SafeMinXY = 185.f * ShahedAuthoredScale;
                    SafeMaxXY = 240.f * ShahedAuthoredScale;
                    SafeMaxH  = 105.f * ShahedAuthoredScale;
                }
                else
                {
                    SafeMinXY = 370.f;
                    SafeMaxXY = 485.f;
                    SafeMaxH  = 180.f;
                }
            }
            else if (IsJetAircraft())
            {
                SafeMinXY = 1100.f;
                SafeMaxXY = 1550.f;
                SafeMaxH  = 520.f;
            }
            else if (UKL == TEXT("airlift"))
            {
                SafeMinXY = 880.f;
                SafeMaxXY = 1080.f;
                SafeMaxH  = 420.f;
            }
            else if (UKL == TEXT("heavylift"))
            {
                SafeMinXY = 1000.f;
                SafeMaxXY = 1240.f;
                SafeMaxH  = 460.f;
            }
            else
            {
                SafeMinXY = 950.f;
                SafeMaxXY = 1320.f;
                SafeMaxH  = 480.f;
            }
        }
        else if (Def.Category == EWW3Category::Naval)
        {
            if (bResolvedCycle8LandingCraftHD)
            {
                SafeMinXY = 1100.f;
                SafeMaxXY = 1650.f;
                SafeMaxH  = 700.f;
            }
            else if (bResolvedCycle4MissileBoatHD || UKL == TEXT("boat") || UKL == TEXT("fast"))
            {
                SafeMinXY = 820.f;
                SafeMaxXY = 1100.f;
                SafeMaxH  = 520.f;
            }
            else if (bResolvedCycle5DestroyerHD)
            {
                SafeMinXY = 2000.f;
                SafeMaxXY = 2550.f;
                SafeMaxH  = 1000.f;
            }
            else if (bResolvedCycle7SubmarineHD)
            {
                SafeMinXY = 1300.f;
                SafeMaxXY = 1800.f;
                SafeMaxH  = 700.f;
            }
            else if (bResolvedCycle7CarrierHD)
            {
                SafeMinXY = 2700.f;
                SafeMaxXY = 3400.f;
                SafeMaxH  = 1250.f;
            }
            else
            {
                SafeMinXY = 900.f;
                SafeMaxXY = 2800.f;
                SafeMaxH  = 1100.f;
            }
        }

        if (SafeMinXY > 0.f && RawMaxXY > KINDA_SMALL_NUMBER && (RawMaxXY * UniformScale) < SafeMinXY)
        {
            UniformScale = SafeMinXY / RawMaxXY;
        }
        if (RawMaxXY > KINDA_SMALL_NUMBER && (RawMaxXY * UniformScale) > SafeMaxXY)
        {
            UniformScale = SafeMaxXY / RawMaxXY;
        }
        if (SafeMinH > 0.f && RawH > KINDA_SMALL_NUMBER && (RawH * UniformScale) < SafeMinH)
        {
            UniformScale = SafeMinH / RawH;
        }
        if (RawH > KINDA_SMALL_NUMBER && (RawH * UniformScale) > SafeMaxH)
        {
            UniformScale = FMath::Min(UniformScale, SafeMaxH / RawH);
        }
        UniformScale = FMath::Clamp(UniformScale, 0.00001f, 250.f);
    }

    FVector MeshScale(UniformScale);

    // Fix infantry forward facing (+X) cleanly for our newly LBS combat-posed soldiers!
    bool bAlignYaw90 = (Def.Category == EWW3Category::Vehicle || Def.Category == EWW3Category::Aircraft || Def.Category == EWW3Category::Naval)
                    && (BoxSize.Y > BoxSize.X * 1.18f);
    if (Def.Category == EWW3Category::Infantry)
    {
        // glTF +Z forward imports into UE +Y forward -> rotate -90 around Z so soldiers face +X forward cleanly!
        bAlignYaw90 = true;
    }
    else if (bResolvedCycle7HeavyBomberHD || bResolvedCycle8AirliftHD)
    {
        // Cycle 7 HeavyBomber_HD & Cycle 8 Airlift_HD are authored +X forward with wingspan wider than fuselage length along Y
        bAlignYaw90 = false;
    }

    float BottomZ = (float)CombinedBox.Min.Z * MeshScale.Z;
    float GroundClearanceBiasZ = 0.f;
    const bool bIsCycleHDGroundVehicle = (Def.Category == EWW3Category::Vehicle) && (
        bResolvedCycle1DroneCarrierHD ||
        bResolvedCycle3TechnicalHD || bResolvedCycle3DozerHD ||
        bResolvedCycle4SAMLauncherHD || bResolvedCycle4MLRSHD || bResolvedCycle4RadarSiteHD ||
        bResolvedCycle5IFVHD ||
        bResolvedCycle6MBTWestHD || bResolvedCycle6MBTEastHD ||
        bResolvedCycle6JLTVMRAPHD || bResolvedCycle6HEMTTSupplyHD ||
        bResolvedCycle7SPGHowitzerHD ||
        bResolvedCycle8EWVehicleHD || bResolvedCycle8SuperTankHD);
    if (bIsCycleHDGroundVehicle && LoadedMeshes.Num() > 0 && LoadedMeshes[0])
    {
        // Compute exact lowest tire/track vertex Z from Bounds.Origin.Z - Bounds.BoxExtent.Z + clean slope clearance bias
        const FBoxSphereBounds B = LoadedMeshes[0]->GetBounds();
        const float PreciseMinZ = static_cast<float>(B.Origin.Z - B.BoxExtent.Z);
        BottomZ = PreciseMinZ * static_cast<float>(MeshScale.Z);
        // Cycle 4/5/6/7/8 Grounding Polish: MilTechnical_HD +16cm, JLTV/HEMTT +20cm, DroneCarrier +18cm, EW_Vehicle_HD +14cm wheeled clearance, tracked/heavy HD chassis (incl. SPG Howitzer & SuperTank) +6cm!
        GroundClearanceBiasZ = bResolvedCycle3TechnicalHD ? 16.f
            : ((bResolvedCycle6JLTVMRAPHD || bResolvedCycle6HEMTTSupplyHD) ? 20.f
            : (bResolvedCycle1DroneCarrierHD ? 18.f
            : (bResolvedCycle8EWVehicleHD ? 14.f : 6.f)));
    }
    else if (bResolvedCycle8LandingCraftHD && LoadedMeshes.Num() > 0 && LoadedMeshes[0])
    {
        // Cycle 8 LandingCraft_HD (LCAC hovercraft): rides cleanly right atop the water surface (0 cm draft!)
        const FBoxSphereBounds B = LoadedMeshes[0]->GetBounds();
        const float PreciseMinZ = static_cast<float>(B.Origin.Z - B.BoxExtent.Z);
        BottomZ = PreciseMinZ * static_cast<float>(MeshScale.Z);
        GroundClearanceBiasZ = 0.f;
    }
    else if (bResolvedCycle7SubmarineHD && LoadedMeshes.Num() > 0 && LoadedMeshes[0])
    {
        // Cycle 7 Submarine_HD: seat slightly submerged (~34% hull height) so sail/conning tower & upper hull slice cleanly through the water!
        const FBoxSphereBounds B = LoadedMeshes[0]->GetBounds();
        const float PreciseMinZ = static_cast<float>(B.Origin.Z - B.BoxExtent.Z);
        const float SubScaledHeight = static_cast<float>(B.BoxExtent.Z) * 2.0f * static_cast<float>(MeshScale.Z);
        BottomZ = PreciseMinZ * static_cast<float>(MeshScale.Z);
        GroundClearanceBiasZ = -FMath::Clamp(SubScaledHeight * 0.34f, 45.f, 130.f);
    }
    else if (bResolvedCycle7CarrierHD && LoadedMeshes.Num() > 0 && LoadedMeshes[0])
    {
        // Cycle 7 Carrier_HD: seat hull waterline cleanly with subtle -18cm draft so flight deck rides proudly above sea swells
        const FBoxSphereBounds B = LoadedMeshes[0]->GetBounds();
        const float PreciseMinZ = static_cast<float>(B.Origin.Z - B.BoxExtent.Z);
        BottomZ = PreciseMinZ * static_cast<float>(MeshScale.Z);
        GroundClearanceBiasZ = -18.f;
    }
    else if ((bResolvedCycle9LeaderHD || bResolvedCycle10InfantryHD) && LoadedMeshes.Num() > 0 && LoadedMeshes[0])
    {
        // Cycle 9 HD 3D Bloc Leaders & Cycle 10 HD Anatomic Infantry: exact boot-bottom grounding at Min.Z = 0!
        const FBoxSphereBounds B = LoadedMeshes[0]->GetBounds();
        const float PreciseMinZ = static_cast<float>(B.Origin.Z - B.BoxExtent.Z);
        BottomZ = PreciseMinZ * static_cast<float>(MeshScale.Z);
        GroundClearanceBiasZ = 0.f;
    }
    else if ((bResolvedCycle9AutocannonBunkerHD || bResolvedCycle9MissileBatteryHD) && LoadedMeshes.Num() > 0 && LoadedMeshes[0])
    {
        // Cycle 9 HD Frontline Base Defenses: seat concrete base flush onto compound pad (zero floating!)
        const FBoxSphereBounds B = LoadedMeshes[0]->GetBounds();
        const float PreciseMinZ = static_cast<float>(B.Origin.Z - B.BoxExtent.Z);
        BottomZ = PreciseMinZ * static_cast<float>(MeshScale.Z);
        GroundClearanceBiasZ = 2.f;
    }
    else if (Def.Category == EWW3Category::Vehicle && LoadedMeshes.Num() > 0 && LoadedMeshes[0]
        && (Def.MeshKey.Contains(TEXT("humvee"), ESearchCase::IgnoreCase) || LoadedMeshes[0]->GetName().Contains(TEXT("humvee"), ESearchCase::IgnoreCase)))
    {
        // Legacy m_humvee mesh sits ~34cm deep in desert slopes unless lifted by its exact wheel-bottom clearance
        const FBoxSphereBounds B = LoadedMeshes[0]->GetBounds();
        BottomZ = static_cast<float>(B.Origin.Z - B.BoxExtent.Z) * static_cast<float>(MeshScale.Z);
        GroundClearanceBiasZ = 34.f;
    }
    if (bResolvedCohVehicle && bHasCohSpec)
    {
        // Harmonized CoH vehicle scales on authored desert maps:
        // Abrams 762 cm / T-72A 743 cm (0.78x), Bradley 584 cm / BMP-1 566 cm / LAV-25 559 cm (0.84x),
        // BTR-80 597 cm (0.78x), Humvee 434 cm (0.88x), Hilux 443-452 cm (0.86x) — exact parity with Cycle HD armor!
        float CohVehScale = 1.0f;
        if (bAuthoredMap)
        {
            if (FCString::Strcmp(ResolvedCohSpec.Name, TEXT("M1151_Humvee")) == 0)
            {
                CohVehScale = 0.88f;
            }
            else if (FCString::Strcmp(ResolvedCohSpec.Name, TEXT("Hilux_DShK")) == 0
                || FCString::Strcmp(ResolvedCohSpec.Name, TEXT("Hilux_ZU23")) == 0)
            {
                CohVehScale = 0.86f;
            }
            else if (FCString::Strcmp(ResolvedCohSpec.Name, TEXT("M2A3_Bradley")) == 0
                || FCString::Strcmp(ResolvedCohSpec.Name, TEXT("BMP1")) == 0
                || FCString::Strcmp(ResolvedCohSpec.Name, TEXT("LAV25")) == 0)
            {
                CohVehScale = 0.84f;
            }
            else
            {
                CohVehScale = 0.78f;
            }
        }
        if (ModelPivot)
        {
            ModelPivot->SetRelativeScale3D(FVector(CohVehScale));
        }
        TargetDim = ResolvedCohSpec.OverallLenCm * CohVehScale;
        VisualRadius = FMath::Max(ResolvedCohSpec.OverallLenCm, ResolvedCohSpec.WidthCm) * 0.48f * CohVehScale;
        VisualHeight = ResolvedCohSpec.HeightCm * CohVehScale;
        CohWheelRadiusCm = ResolvedCohSpec.WheelRadiusCm * CohVehScale;
        CohTrackHalfGaugeCm = ResolvedCohSpec.TrackHalfGaugeCm * CohVehScale;
        bAlignYaw90 = false;
        BottomZ = 0.f;
        GroundClearanceBiasZ = 0.f;
    }
    else if (bResolvedAuthoredDesertBuilding && LoadedMeshes.Num() > 0 && LoadedMeshes[0])
    {
        // Authored desert kit structures are modeled at true 1:1 cm scale with base-center pivot (Min.Z = 0)
        const FVector KitExt = LoadedMeshes[0]->GetBounds().BoxExtent * AuthoredBuildingScale;
        TargetDim = FMath::Max<float>(static_cast<float>(KitExt.X), static_cast<float>(KitExt.Y)) * 2.0f;
        VisualRadius = FMath::Clamp(TargetDim * 0.52f, 210.f, 780.f);
        VisualHeight = FMath::Clamp(static_cast<float>(KitExt.Z) * 2.0f, 180.f, 960.f);
        bAlignYaw90 = false;
        BottomZ = 0.f;
        GroundClearanceBiasZ = 0.f;
    }
    // Cache accurate scaled XY half-extents for oriented building OBB navigation obstacles!
    if (IsBuilding())
    {
        FVector RawHalf = FVector::ZeroVector;
        if (bResolvedAuthoredDesertBuilding && LoadedMeshes.Num() > 0 && LoadedMeshes[0])
        {
            RawHalf = LoadedMeshes[0]->GetBounds().BoxExtent * AuthoredBuildingScale;
        }
        else
        {
            RawHalf = CombinedBox.GetExtent() * MeshScale;
        }
        const float HalfX = bAlignYaw90 ? static_cast<float>(RawHalf.Y) : static_cast<float>(RawHalf.X);
        const float HalfY = bAlignYaw90 ? static_cast<float>(RawHalf.X) : static_cast<float>(RawHalf.Y);
        const float HalfZ = static_cast<float>(RawHalf.Z);
        BuildingObstacleHalfExtents = FVector(
            FMath::Clamp(HalfX, 120.f, 1800.f),
            FMath::Clamp(HalfY, 120.f, 1800.f),
            FMath::Clamp(HalfZ, 120.f, 1200.f));
    }
    const FRotator MeshRot = bAlignYaw90 ? FRotator(0.f, -90.f, 0.f) : FRotator::ZeroRotator;
    const FVector GroundOffset = (bResolvedCohVehicle || bResolvedAuthoredDesertBuilding) ? FVector::ZeroVector : MeshRot.RotateVector(FVector(-(float)BoxCenter.X * MeshScale.X, -(float)BoxCenter.Y * MeshScale.Y, 0.f));

    // Apply M_WW3_CoH3_MilContainer ONLY when a building mesh has no materials or is a primitive fallback cube/cylinder;
    // preserve real multi-material Blender bloc building PBR materials with subtle bloc/faction accent tint.
    UMaterialInterface* MilContainerMat = (Def.Category == EWW3Category::Building && GM) ? GM->GetMilContainerMaterial() : nullptr;
    const EWW3VisualBloc UnitBloc = FWW3FactionVisualRegistry::ResolveBloc(FactionKey);
    const FLinearColor BlocAccentCol = FWW3FactionVisualRegistry::GetBlocAccentColor(UnitBloc);

    auto AttachSubMeshes = [&](USceneComponent* ParentComp, bool bUseBodyForFirst) -> UStaticMeshComponent*
    {
        UStaticMeshComponent* FirstComp = nullptr;
        for (int32 i = 0; i < LoadedMeshes.Num(); ++i)
        {
            UStaticMeshComponent* Comp = nullptr;
            if (bUseBodyForFirst && i == 0)
            {
                Comp = Body;
            }
            else
            {
                Comp = NewObject<UStaticMeshComponent>(this);
                Comp->SetupAttachment(ParentComp);
                Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Comp->SetGenerateOverlapEvents(false);
                Comp->CastShadow = true;
                Comp->SetCanEverAffectNavigation(false);
                Comp->SetReceivesDecals(false);
                Comp->RegisterComponent();
                ExtraParts.Add(Comp);
            }
            if (i == 0) FirstComp = Comp;
            Comp->SetReceivesDecals(false);
            Comp->SetStaticMesh(LoadedMeshes[i]);
            const int32 NumM = Comp->GetNumMaterials();
            const bool bIsPrimitiveFallback = GM && (LoadedMeshes[i] == GM->CubeMesh || LoadedMeshes[i] == GM->CylinderMesh);
            const bool bIsRealHumanSoldier = (Def.Category == EWW3Category::Infantry)
                && IsRealHumanOrLeaderMesh(LoadedMeshes[i], SoldierArchetypeKey);
            // Cycle 11: Bloc-authentic 2K uniform camo swap on Rifle/ATGM/Medic HD meshes ONLY
            // (keep Sniper_HD Ghillie, SpecOps_HD NightBlack, and Force Commanders' hero uniforms untouched!).
            const FString MeshName = LoadedMeshes[i] ? LoadedMeshes[i]->GetName() : FString();
            const bool bWantsBlocUniformCamo = bIsRealHumanSoldier
                && !Def.IsForceCommanderUnit()
                && (MeshName.Contains(TEXT("SM_WW3_Inf_Rifle_HD"), ESearchCase::IgnoreCase)
                    || MeshName.Contains(TEXT("SM_WW3_Inf_ATGM_HD"), ESearchCase::IgnoreCase)
                    || MeshName.Contains(TEXT("SM_WW3_Inf_Medic_HD"), ESearchCase::IgnoreCase));
            UMaterialInterface* BlocUniformCamoMat = bWantsBlocUniformCamo
                ? ResolveBlocInfantryUniformCamo(UnitBloc)
                : nullptr;
            auto IsDefaultOrMissingSlotMat = [](const UMaterialInterface* M) -> bool
            {
                if (!M) return true;
                const FString MatPath = M->GetPathName();
                return MatPath.Contains(TEXT("/Engine/BasicShapes/")) || MatPath.Contains(TEXT("WorldGridMaterial"));
            };

            // Preserve real multi-textured PBR materials on ALL buildings, Bloc Leaders & real human soldiers;
            // ONLY apply MilContainerMat to a building slot if it is nullptr, an /Engine/BasicShapes/ default, or a primitive fallback!
            // NEVER overwrite real human skin / officer uniform / camo materials with MilContainerMat or flat grey!
            const FLinearColor RawFacCol(
                FMath::Clamp(Faction.Color.R * 0.60f, 0.05f, 0.48f),
                FMath::Clamp(Faction.Color.G * 0.60f, 0.05f, 0.48f),
                FMath::Clamp(Faction.Color.B * 0.60f, 0.05f, 0.48f),
                1.f);
            const FLinearColor NationCamoTint = FWW3FactionVisualRegistry::GetNationVehicleCamoTint(FactionKey);
            const FLinearColor TacticalFacCol = (Def.Category == EWW3Category::Building)
                ? FMath::Lerp(BlocAccentCol, RawFacCol, 0.45f)
                : ((Def.Category == EWW3Category::Vehicle) ? NationCamoTint : RawFacCol);
            const float TintStr = (Def.Category == EWW3Category::Building) ? 0.12f : (Def.Category == EWW3Category::Infantry ? (Def.IsForceCommanderUnit() ? 0.18f : 0.06f) : 0.24f);

            const int32 SlotCount = FMath::Max(1, NumM);
            const bool bIsShahedDroneMesh = LoadedMeshes[i] && MeshName.Contains(TEXT("SM_WW3_Drone_Shahed"), ESearchCase::IgnoreCase);
            const bool bPreserveAuthoredMultiMatPBR =
                bResolvedNationLeaderHD
                || bResolvedMissileSiloHD
                || bResolvedCycle1DroneCarrierHD
                || (IsHeroUnit() && LoadedMeshes[i] && (LoadedMeshes[i]->GetPathName().Contains(TEXT("/Assets/Leaders/SM_WW3_Leader_")) || MeshName.StartsWith(TEXT("SM_WW3_Leader_"))))
                || (LoadedMeshes[i] && (MeshName.Contains(TEXT("SM_WW3_MissileSilo"), ESearchCase::IgnoreCase) || MeshName.Contains(TEXT("SM_WW3_Unit_DroneCarrier"), ESearchCase::IgnoreCase)));
            if (bPreserveAuthoredMultiMatPBR)
            {
                // Preserve 100% of authored multi-material PBR slots (clerical robes/suits/uniforms, Missile Silo steel/concrete, 8x8 Shahed Drone Carrier!)
                Comp->EmptyOverrideMaterials();
            }
            // Keep authored /Game/Vehicles/Coh/ (MI_Veh_*) and /Game/Environment/Desert/Kit/ (MI_Kit_*) materials 100% untouched
            // (CoH vehicles are wrapped in WrapScorchMIDs below solely to drive TrackScrollU and DamageScorch).
            if (!bResolvedCohVehicle && !bResolvedAuthoredDesertBuilding && !bPreserveAuthoredMultiMatPBR)
            {
                for (int32 mi = 0; mi < SlotCount; ++mi)
                {
                    UMaterialInterface* BaseM = (mi < NumM) ? Comp->GetMaterial(mi) : nullptr;
                    if (bIsShahedDroneMesh)
                    {
                        // Preserve all 5 authored Shahed-136 PBR material slots (never brighten with team/white tint!);
                        // gently tone MI_Mat_Shahed_Body to matte tactical olive-grey / weathered tan under desert sun while keeping radome/prop/metal/stencil dark!
                        if (BaseM)
                        {
                            const TArray<FStaticMaterial>& StaticMats = LoadedMeshes[i]->GetStaticMaterials();
                            const FString SlotNameStr = StaticMats.IsValidIndex(mi) ? StaticMats[mi].MaterialSlotName.ToString() : FString();
                            const FString MatNameStr = BaseM->GetName();
                            if (SlotNameStr.Contains(TEXT("Shahed_Body"), ESearchCase::IgnoreCase)
                                || MatNameStr.Contains(TEXT("Shahed_Body"), ESearchCase::IgnoreCase))
                            {
                                if (UMaterialInstanceDynamic* ShahedBodyMID = UMaterialInstanceDynamic::Create(BaseM, this))
                                {
                                    FLinearColor ExistingBC;
                                    if (ShahedBodyMID->GetVectorParameterValue(FHashedMaterialParameterInfo(FName(TEXT("BaseColor"))), ExistingBC))
                                    {
                                        ShahedBodyMID->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.38f, 0.37f, 0.33f, 1.f));
                                        ShahedBodyMID->SetScalarParameterValue(TEXT("Roughness"), 0.68f);
                                    }
                                    Comp->SetMaterial(mi, ShahedBodyMID);
                                }
                            }
                        }
                        continue;
                    }
                    if (bIsRealHumanSoldier)
                    {
                        // Cycle 11: Swap ONLY the Mat_Inf_Uniform slot to bloc-authentic 2K camo (East EMR Digiflora,
                        // Axis Desert Officer, Pacific Type21; West keeps default MI_C10_Inf_Modern_Multicam).
                        // NEVER touch Mat_HumanSkin, Mat_TacGear, or Mat_Metal_Gunmetal!
                        bool bAppliedBlocCamo = false;
                        if (BlocUniformCamoMat && LoadedMeshes[i])
                        {
                            const TArray<FStaticMaterial>& StaticMats = LoadedMeshes[i]->GetStaticMaterials();
                            if (StaticMats.IsValidIndex(mi)
                                && StaticMats[mi].MaterialSlotName.ToString().Contains(TEXT("Inf_Uniform"), ESearchCase::IgnoreCase))
                            {
                                Comp->SetMaterial(mi, BlocUniformCamoMat);
                                bAppliedBlocCamo = true;
                            }
                        }
                        // Preserve authentic human skin, officer uniform, and camo PBR materials untouched;
                        // replace ONLY missing/WorldGridMaterial flat grey fallback slots with warm tactical camo olive!
                        if (!bAppliedBlocCamo && IsDefaultOrMissingSlotMat(BaseM) && GM && GM->BaseMaterial)
                        {
                            if (UMaterialInstanceDynamic* SafeClothMID = UMaterialInstanceDynamic::Create(GM->BaseMaterial, this))
                            {
                                const FLinearColor UniformCol = FMath::Lerp(BlocAccentCol, FLinearColor(0.32f, 0.34f, 0.25f, 1.f), 0.55f);
                                SafeClothMID->SetVectorParameterValue(TEXT("Color"), UniformCol);
                                Comp->SetMaterial(mi, SafeClothMID);
                            }
                        }
                    }
                    else if (MilContainerMat && (bIsPrimitiveFallback || IsDefaultOrMissingSlotMat(BaseM)))
                    {
                        Comp->SetMaterial(mi, MilContainerMat);
                    }
                    else if (BaseM)
                    {
                        // Preserve authentic multi-textured building & vehicle PBR materials (only set optional FactionColor parameter if exposed)
                        if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseM, this))
                        {
                            MID->SetVectorParameterValue(TEXT("FactionColor"), TacticalFacCol);
                            MID->SetScalarParameterValue(TEXT("FactionTintStrength"), TintStr);
                            Comp->SetMaterial(mi, MID);
                        }
                    }
                }
            }
            Comp->SetRelativeLocation(FVector(GroundOffset.X, GroundOffset.Y, -BottomZ + GroundClearanceBiasZ));
            Comp->SetRelativeScale3D(MeshScale);
            Comp->SetRelativeRotation(MeshRot);
            Comp->SetVisibility(true);
        }
        return FirstComp;
    };

    // 3. Infantry render as organic 4-Soldier CoH3 Tactical Fireteams (AND animate 1-man Faction Leaders with the same pivot!)
    if (Def.Category == EWW3Category::Infantry && LoadedMeshes.Num() > 0)
    {
        SoldierMeshScaleZ  = static_cast<float>(MeshScale.Z);
        SoldierMeshBaseXY  = FVector2D(static_cast<float>(GroundOffset.X), static_cast<float>(GroundOffset.Y));
        // Reset any previously acquired skeletal infantry pool handles on rebuild
        if (InfantryVisualHandles.Num() > 0 && GetWorld())
        {
            if (UWW3InfantryVisualSubsystem* InfSys = GetWorld()->GetSubsystem<UWW3InfantryVisualSubsystem>())
            {
                for (int32 H : InfantryVisualHandles)
                {
                    if (H != INDEX_NONE) InfSys->ReleaseSoldier(H);
                }
            }
        }
        InfantryVisualHandles.Reset();
        SquadMeshComps.Reset();

        const bool bSingleModel = Def.IsSingleModelInfantry();
        const int32 NumSoldiers = bSingleModel ? 1 : 4;
        const bool bAuthoredInfScale = (GM && GM->bIsAuthoredMap);
        const float SpreadScale = bAuthoredInfScale ? 0.85f : 1.0f;
        const float AuthoredSkelScale = bAuthoredInfScale ? (IsHeroUnit() ? 0.90f : 0.84f) : 1.0f;
        const FVector NomOffsets[4] = {
            FVector( 115.f,  -20.f, 0.f) * SpreadScale,  // Pointman (tight CoH sandbag-compatible organic spread)
            FVector( -15.f, -135.f, 0.f) * SpreadScale,  // Left flanker
            FVector( -25.f,  130.f, 0.f) * SpreadScale,  // Right flanker
            FVector(-130.f,   30.f, 0.f) * SpreadScale   // Squad NCO
        };
        const float NomYaws[4] = { -6.f, -24.f, 22.f, 11.f };
        const float NomStiffness[4] = { 8.1f, 7.1f, 6.4f, 5.7f };

        for (int32 s = 0; s < NumSoldiers; ++s)
        {
            BaseSquadOffsets[s] = bSingleModel
                ? FVector::ZeroVector
                : (NomOffsets[s] + FVector(FMath::FRandRange(-32.f, 32.f) * SpreadScale, FMath::FRandRange(-32.f, 32.f) * SpreadScale, 0.f));
            DefaultSquadOffsets[s]   = BaseSquadOffsets[s];
            CoverSnapLocalOffsets[s] = BaseSquadOffsets[s];
            BaseSquadYaws[s]         = bSingleModel ? 0.f : (NomYaws[s] + FMath::FRandRange(-12.f, 12.f));
            BaseSquadScales[s]       = bSingleModel ? 1.0f : FMath::FRandRange(0.95f, 1.05f);
            BaseSquadPhaseOffsets[s] = FMath::FRandRange(0.f, 6.283185f);
            BaseSquadFreqJitter[s]   = FMath::FRandRange(0.91f, 1.09f);
            SoldierFallPitchSign[s]  = (FMath::FRand() < 0.65f) ? -1.f : 1.f;
            SoldierFallRollSign[s]   = (FMath::FRand() < 0.5f) ? -1.f : 1.f;
            SoldierYawDeg[s]         = BaseSquadYaws[s];
            SquadLastPoseIdx[s]      = 0;
            SoldierLagOffset[s]      = FVector2D::ZeroVector;
            SoldierSpringStiffness[s]= bSingleModel ? 8.5f : FMath::Clamp(NomStiffness[s] + FMath::FRandRange(-0.25f, 0.35f), 5.5f, 8.5f);

            USceneComponent* Piv = NewObject<USceneComponent>(this);
            Piv->SetupAttachment(ModelPivot);
            Piv->SetRelativeLocation(BaseSquadOffsets[s]);
            Piv->SetRelativeRotation(FRotator(0.f, BaseSquadYaws[s], 0.f));
            Piv->SetRelativeScale3D(FVector(BaseSquadScales[s]));
            Piv->RegisterComponent();
            SquadPivots.Add(Piv);

            UStaticMeshComponent* SoldierMeshComp = nullptr;
            if (s == 0)
            {
                Body->AttachToComponent(Piv, FAttachmentTransformRules::KeepRelativeTransform);
                SoldierMeshComp = AttachSubMeshes(Piv, true);
            }
            else
            {
                SoldierMeshComp = AttachSubMeshes(Piv, false);
            }
            SquadMeshComps.Add(SoldierMeshComp);

            // Wave 7: ALL infantry AND Force Commanders (cleric) use rigged skeletal human characters with bespoke role gear & nation uniform colors!
            int32 SkelHandle = INDEX_NONE;
            const bool bAllowSkeletalSoldier = true;
            const bool bIsOfficerLeader = IsHeroUnit();
            const EWW3InfantryRoleWeapon RoleWep = ResolveInfantryRoleWeapon(Def, bIsOfficerLeader);
            if (bAllowSkeletalSoldier && UWW3InfantryVisualSubsystem::IsSkeletalInfantryEnabled() && GetWorld())
            {
                if (UWW3InfantryVisualSubsystem* InfSys = GetWorld()->GetSubsystem<UWW3InfantryVisualSubsystem>())
                {
                    SkelHandle = InfSys->AcquireSoldier(Piv, FactionKey, s, AuthoredSkelScale, RoleWep, bIsOfficerLeader);
                    if (SkelHandle != INDEX_NONE && SoldierMeshComp)
                    {
                        SoldierMeshComp->SetVisibility(false, false);
                        SoldierMeshComp->SetHiddenInGame(true, false);
                    }
                }
            }
            InfantryVisualHandles.Add(SkelHandle);
        }
    }
    else
    {
        AttachSubMeshes(ModelPivot, true);
    }

    // 3-Silo. Animated Strategic Missile Silo (uplink) twin sliding blast doors seated at (0,0,0) relative to Body + red-amber warning strobe light!
    if (IsBuilding() && Def.Key.ToString().ToLower() == TEXT("uplink") && GM && Body)
    {
        auto AttachSiloDoor = [&](const TCHAR* CompName, const TCHAR* AssetPath) -> UStaticMeshComponent*
        {
            UStaticMesh* DoorMesh = GM->ResolveMesh(AssetPath, NAME_None);
            if (!DoorMesh)
            {
                const FString ShortN = FPackageName::GetShortName(AssetPath);
                DoorMesh = GM->ResolveMesh(FString::Printf(TEXT("%s/StaticMeshes/%s"), AssetPath, *ShortN), NAME_None);
            }
            if (!DoorMesh) return nullptr;
            UStaticMeshComponent* DoorComp = NewObject<UStaticMeshComponent>(this, CompName);
            DoorComp->SetupAttachment(Body);
            DoorComp->SetStaticMesh(DoorMesh);
            DoorComp->EmptyOverrideMaterials();
            DoorComp->SetRelativeLocation(FVector::ZeroVector);
            DoorComp->SetRelativeRotation(FRotator::ZeroRotator);
            DoorComp->SetRelativeScale3D(FVector::OneVector);
            DoorComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            DoorComp->SetGenerateOverlapEvents(false);
            DoorComp->CastShadow = true;
            DoorComp->SetCanEverAffectNavigation(false);
            DoorComp->SetReceivesDecals(false);
            DoorComp->RegisterComponent();
            return DoorComp;
        };

        SiloDoorLComp = AttachSiloDoor(TEXT("SiloDoorLComp"), TEXT("/Game/Assets/Cycle1/SM_WW3_MissileSilo_DoorL"));
        SiloDoorRComp = AttachSiloDoor(TEXT("SiloDoorRComp"), TEXT("/Game/Assets/Cycle1/SM_WW3_MissileSilo_DoorR"));

        if (ModelPivot && FApp::CanEverRender())
        {
            SiloWarningLight = NewObject<UPointLightComponent>(this, TEXT("SiloWarningLight"));
            SiloWarningLight->SetupAttachment(ModelPivot);
            SiloWarningLight->SetRelativeLocation(FVector(0.f, 0.f, 460.f));
            SiloWarningLight->SetLightColor(FLinearColor(1.0f, 0.28f, 0.04f));
            SiloWarningLight->SetAttenuationRadius(1800.f);
            SiloWarningLight->SetIntensity(0.f);
            SiloWarningLight->SetCastShadows(false);
            SiloWarningLight->RegisterComponent();
        }
    }

    // 3a-Coh. Assemble Wave A modular desert vehicle parts (1:1 cm pivots, GunPivot elevation/recoil, Track MIDs, spinning/steering WheelComps)
    if (bResolvedCohVehicle && bHasCohSpec && GM && ModelPivot)
    {
        auto WrapScorchMIDs = [&](UStaticMeshComponent* Comp, UMaterialInstanceDynamic** OutFirstMID)
        {
            if (!Comp) return;
            const int32 NM = Comp->GetNumMaterials();
            for (int32 mi = 0; mi < NM; ++mi)
            {
                if (UMaterialInterface* BM = Comp->GetMaterial(mi))
                {
                    UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(BM);
                    if (!MID)
                    {
                        MID = UMaterialInstanceDynamic::Create(BM, this);
                        if (MID) Comp->SetMaterial(mi, MID);
                    }
                    if (MID)
                    {
                        MID->SetScalarParameterValue(TEXT("DamageScorch"), 0.f);
                        CohDamageMIDs.Add(MID);
                        const FString SlotName = Comp->GetMaterialSlotNames().IsValidIndex(mi) ? Comp->GetMaterialSlotNames()[mi].ToString() : FString();
                        const bool bIsTrackRubber = BM->GetName().Contains(TEXT("TrackRubber")) || SlotName.Contains(TEXT("TrackRubber"));
                        if (OutFirstMID && (bIsTrackRubber || *OutFirstMID == nullptr)) *OutFirstMID = MID;
                    }
                }
            }
        };
        auto ResolveCohPart = [&](const TCHAR* PartSuffix) -> UStaticMesh*
        {
            const FString P = FString::Printf(TEXT("/Game/Vehicles/Coh/%s/SM_%s_%s"), ResolvedCohSpec.Name, ResolvedCohSpec.Name, PartSuffix);
            return GM->ResolveMesh(P, NAME_None);
        };

        Body->SetRelativeLocation(FVector::ZeroVector);
        Body->SetRelativeRotation(FRotator::ZeroRotator);
        Body->SetRelativeScale3D(FVector::OneVector);
        WrapScorchMIDs(Body, nullptr);

        if (UStaticMesh* TurM = ResolveCohPart(TEXT("Turret")); TurM && TurretPivot && TurretMesh)
        {
            TurretPivot->SetRelativeLocation(ResolvedCohSpec.TurretOffCm);
            TurretPivot->SetRelativeRotation(FRotator::ZeroRotator);
            TurretMesh->SetStaticMesh(TurM);
            TurretMesh->SetRelativeLocation(FVector::ZeroVector);
            TurretMesh->SetRelativeRotation(FRotator::ZeroRotator);
            TurretMesh->SetRelativeScale3D(FVector::OneVector);
            TurretMesh->SetVisibility(true);
            TurretMeshBaseRelLoc = FVector::ZeroVector;
            WrapScorchMIDs(TurretMesh, nullptr);
            bHasIndependentTurret = true;
            TurretYawDeg = 0.f;
        }
        if (UStaticMesh* GunM = ResolveCohPart(TEXT("Gun")); GunM && GunPivot && GunMesh)
        {
            GunPivot->SetRelativeLocation(ResolvedCohSpec.GunOffCm);
            GunPivot->SetRelativeRotation(FRotator::ZeroRotator);
            GunMesh->SetStaticMesh(GunM);
            GunMesh->SetRelativeLocation(FVector::ZeroVector);
            GunMesh->SetRelativeRotation(FRotator::ZeroRotator);
            GunMesh->SetRelativeScale3D(FVector::OneVector);
            GunMesh->SetVisibility(true);
            GunMeshBaseRelLoc = FVector::ZeroVector;
            WrapScorchMIDs(GunMesh, nullptr);
        }
        if (ResolvedCohSpec.bTracked)
        {
            if (UStaticMesh* TrL = ResolveCohPart(TEXT("Track_L")); TrL && TrackMeshL)
            {
                TrackMeshL->SetStaticMesh(TrL);
                TrackMeshL->SetRelativeLocation(ResolvedCohSpec.TrackOffLCm);
                TrackMeshL->SetRelativeRotation(FRotator::ZeroRotator);
                TrackMeshL->SetRelativeScale3D(FVector::OneVector);
                TrackMeshL->SetVisibility(true);
                UMaterialInstanceDynamic* FirstL = nullptr;
                WrapScorchMIDs(TrackMeshL, &FirstL);
                CohTrackMIDL = FirstL;
            }
            if (UStaticMesh* TrR = ResolveCohPart(TEXT("Track_R")); TrR && TrackMeshR)
            {
                TrackMeshR->SetStaticMesh(TrR);
                TrackMeshR->SetRelativeLocation(ResolvedCohSpec.TrackOffRCm);
                TrackMeshR->SetRelativeRotation(FRotator::ZeroRotator);
                TrackMeshR->SetRelativeScale3D(FVector::OneVector);
                TrackMeshR->SetVisibility(true);
                UMaterialInstanceDynamic* FirstR = nullptr;
                WrapScorchMIDs(TrackMeshR, &FirstR);
                CohTrackMIDR = FirstR;
            }
        }
        UStaticMesh* WhL = ResolveCohPart(TEXT("Wheel_L"));
        UStaticMesh* WhR = ResolveCohPart(TEXT("Wheel_R"));
        auto SpawnWheelSet = [&](UStaticMesh* WM, const TArray<FVector>& Offs)
        {
            if (!WM) return;
            for (int32 wi = 0; wi < Offs.Num(); ++wi)
            {
                UStaticMeshComponent* WC = NewObject<UStaticMeshComponent>(this);
                WC->SetupAttachment(ModelPivot);
                WC->SetStaticMesh(WM);
                WC->SetRelativeLocation(Offs[wi]);
                WC->SetRelativeRotation(FRotator::ZeroRotator);
                WC->SetRelativeScale3D(FVector::OneVector);
                WC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                WC->SetGenerateOverlapEvents(false);
                WC->CastShadow = true;
                WC->SetCanEverAffectNavigation(false);
                WC->SetReceivesDecals(false);
                WC->RegisterComponent();
                WrapScorchMIDs(WC, nullptr);
                const int32 CompIdx = WheelComps.Add(WC);
                CohWheelBaseYawDeg.Add(0.f);
                if (ResolvedCohSpec.SteerAxles.Contains(wi))
                {
                    CohSteerWheelIndices.Add(CompIdx);
                }
            }
        };
        SpawnWheelSet(WhL, ResolvedCohSpec.WheelsL);
        SpawnWheelSet(WhR, ResolvedCohSpec.WheelsR);
        CohLastDamageScorch = 0.f;
    }
    // 3a. Configure independent rotating vehicle / defense turret pivot + mesh when split meshes resolved cleanly
    else if (SplitHullMesh && SplitTurretMesh && TurretPivot && TurretMesh)
    {
        TurretMesh->SetStaticMesh(SplitTurretMesh);
        const FLinearColor NationCamoTint = FWW3FactionVisualRegistry::GetNationVehicleCamoTint(FactionKey);
        const FLinearColor TacticalFacCol = (Def.Category == EWW3Category::Vehicle)
            ? NationCamoTint
            : FLinearColor(
                FMath::Clamp(Faction.Color.R * 0.60f, 0.05f, 0.48f),
                FMath::Clamp(Faction.Color.G * 0.60f, 0.05f, 0.48f),
                FMath::Clamp(Faction.Color.B * 0.60f, 0.05f, 0.48f),
                1.f);
        const int32 NumTM = TurretMesh->GetNumMaterials();
        for (int32 mi = 0; mi < NumTM; ++mi)
        {
            if (UMaterialInterface* BaseM = TurretMesh->GetMaterial(mi))
            {
                if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseM, this))
                {
                    MID->SetVectorParameterValue(TEXT("FactionColor"), TacticalFacCol);
                    MID->SetScalarParameterValue(TEXT("FactionTintStrength"), (Def.Category == EWW3Category::Vehicle) ? 0.24f : 0.12f);
                    TurretMesh->SetMaterial(mi, MID);
                }
            }
        }

        if (bHasWave6SplitTurret)
        {
            // Exact native-scale slewing-ring pivot from Wave 6 Blender turret-splitter manifest!
            const FVector BodyBaseLoc(GroundOffset.X, GroundOffset.Y, -BottomZ + GroundClearanceBiasZ);
            TurretPivot->SetRelativeLocation(BodyBaseLoc + MeshRot.RotateVector(Wave6TurretPivotLocalCm * UniformScale));
            TurretPivot->SetRelativeRotation(FRotator::ZeroRotator);
            TurretMesh->SetRelativeLocation(FVector::ZeroVector);
            TurretMesh->SetRelativeRotation(MeshRot);
            TurretMesh->SetRelativeScale3D(FVector(UniformScale));
        }
        else
        {
            const FBox HullBox = SplitHullMesh->GetBounds().GetBox();
            const FBox TurretBox = SplitTurretMesh->GetBounds().GetBox();
            const FVector TurretSz = TurretBox.GetSize();
            const bool bTurretAlignYaw90 = (TurretSz.Y > TurretSz.X * 1.25f);
            const bool bTurretRecentered = (TurretBox.Min.Z < HullBox.Max.Z * 0.35f);
            if (bTurretRecentered)
            {
                const float TurretRingZ = (static_cast<float>(HullBox.Max.Z) - static_cast<float>(CombinedBox.Min.Z)) * UniformScale;
                TurretPivot->SetRelativeLocation(FVector(0.f, 0.f, TurretRingZ));
                TurretMesh->SetRelativeLocation(FVector(0.f, 0.f, -static_cast<float>(TurretBox.Min.Z) * UniformScale));
            }
            else
            {
                TurretPivot->SetRelativeLocation(FVector(0.f, 0.f, -BottomZ));
                TurretMesh->SetRelativeLocation(FVector(GroundOffset.X, GroundOffset.Y, 0.f));
            }
            TurretPivot->SetRelativeRotation(FRotator::ZeroRotator);
            TurretMesh->SetRelativeRotation(bTurretAlignYaw90 ? FRotator(0.f, -90.f, 0.f) : FRotator::ZeroRotator);
            // Guard split turret bounds so an out-of-scale turret asset can never oversize relative to hull
            float TurretUniformScale = UniformScale;
            const FVector TExt = SplitTurretMesh->GetBounds().BoxExtent;
            const float TRawMaxXY = FMath::Max<float>(static_cast<float>(TExt.X), static_cast<float>(TExt.Y)) * 2.0f;
            const float MaxAllowedTurretXY = FMath::Max(650.f, TargetDim * 1.15f);
            if (TRawMaxXY > KINDA_SMALL_NUMBER && (TRawMaxXY * TurretUniformScale) > MaxAllowedTurretXY)
            {
                TurretUniformScale = MaxAllowedTurretXY / TRawMaxXY;
            }
            TurretMesh->SetRelativeScale3D(FVector(TurretUniformScale));
        }
        TurretMeshBaseRelLoc = TurretMesh->GetRelativeLocation();
        TurretMesh->SetVisibility(true);
        bHasIndependentTurret = true;
        TurretYawDeg = 0.f;
    }

    // 3b. Mirror ww3rts.dev compound dressing on buildings (concrete slab, faction curb trim, waving flag, sandbags, radar!)
    if (IsBuilding())
    {
        BuildCompoundDressing(Faction);
    }
    // 3c. Hyper-realistic Cycle-1 SM_WW3_HeliRotorBlades spinning main & tail rotors + translucent blur disc (safe fallback to sleek rotors; omit on fixed-wing Airlift_HD!)
    else if (IsHeliAircraft() && !bResolvedCycle8AirliftHD && GM)
    {
        const float ActualScaledTopZ = HeightZ * UniformScale;
        const float RotorMastZ = bResolvedCycle5GunshipHD ? FMath::Clamp(ActualScaledTopZ, 180.f, 440.f) : (VisualHeight * 0.90f);
        const float TailRotorZ = bResolvedCycle5GunshipHD ? FMath::Clamp(ActualScaledTopZ * 0.72f, 120.f, 340.f) : (VisualHeight * 0.68f);

        RotorPivot = NewObject<USceneComponent>(this);
        RotorPivot->SetupAttachment(ModelPivot);
        RotorPivot->SetRelativeLocation(bHasTandemRotors
            ? FVector(VisualRadius * 0.44f, 0.f, RotorMastZ)
            : FVector(VisualRadius * 0.04f, 0.f, RotorMastZ));
        RotorPivot->RegisterComponent();

        const float TargetRotorSpanUU = bHasTandemRotors
            ? FMath::Clamp(VisualRadius * 1.25f, 380.f, 760.f)
            : FMath::Clamp(VisualRadius * 1.55f, 400.f, 880.f);
        const float Span = TargetRotorSpanUU / 100.f;

        UStaticMesh* Cycle1RotorMesh = GM->ResolveMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_HeliRotorBlades"), NAME_None);
        if (!Cycle1RotorMesh)
        {
            Cycle1RotorMesh = GM->ResolveMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_HeliRotorBlades/StaticMeshes/SM_WW3_HeliRotorBlades"), NAME_None);
        }

        if (Cycle1RotorMesh)
        {
            const FVector RBox = Cycle1RotorMesh->GetBounds().GetBox().GetSize();
            const float RMaxHoriz = FMath::Max3<float>(static_cast<float>(RBox.X), static_cast<float>(RBox.Y), 1.f);
            const float MainScale = FMath::Clamp(TargetRotorSpanUU / RMaxHoriz, 0.05f, 40.f);

            UStaticMeshComponent* MainRotorComp = NewObject<UStaticMeshComponent>(this);
            MainRotorComp->SetupAttachment(RotorPivot);
            MainRotorComp->SetStaticMesh(Cycle1RotorMesh);
            MainRotorComp->SetRelativeScale3D(FVector(MainScale));
            MainRotorComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            MainRotorComp->CastShadow = false;
            MainRotorComp->SetReceivesDecals(false);
            MainRotorComp->RegisterComponent();
            CompoundProps.Add(MainRotorComp);

            if (bHasTandemRotors)
            {
                // Twin tandem counter-rotating rear rotor mast for CH-47 / Mi-26 heavy-lift helicopters!
                TandemRearRotorPivot = NewObject<USceneComponent>(this);
                TandemRearRotorPivot->SetupAttachment(ModelPivot);
                TandemRearRotorPivot->SetRelativeLocation(FVector(-VisualRadius * 0.48f, 0.f, RotorMastZ + 48.f));
                TandemRearRotorPivot->RegisterComponent();

                UStaticMeshComponent* RearRotorComp = NewObject<UStaticMeshComponent>(this);
                RearRotorComp->SetupAttachment(TandemRearRotorPivot);
                RearRotorComp->SetStaticMesh(Cycle1RotorMesh);
                RearRotorComp->SetRelativeScale3D(FVector(MainScale));
                RearRotorComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                RearRotorComp->CastShadow = false;
                RearRotorComp->SetReceivesDecals(false);
                RearRotorComp->RegisterComponent();
                CompoundProps.Add(RearRotorComp);
            }
            else
            {
                // Tail rotor using scaled Cycle-1 rotor mesh rotated onto tail boom vertical plane
                TailRotorPivot = NewObject<USceneComponent>(this);
                TailRotorPivot->SetupAttachment(ModelPivot);
                TailRotorPivot->SetRelativeLocation(FVector(-VisualRadius * 0.84f, 14.f, TailRotorZ));
                TailRotorPivot->RegisterComponent();

                UStaticMeshComponent* TailRotorComp = NewObject<UStaticMeshComponent>(this);
                TailRotorComp->SetupAttachment(TailRotorPivot);
                TailRotorComp->SetStaticMesh(Cycle1RotorMesh);
                TailRotorComp->SetRelativeRotation(FRotator(0.f, 0.f, 90.f));
                TailRotorComp->SetRelativeScale3D(FVector(MainScale * 0.24f));
                TailRotorComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                TailRotorComp->CastShadow = false;
                TailRotorComp->SetReceivesDecals(false);
                TailRotorComp->RegisterComponent();
                CompoundProps.Add(TailRotorComp);
            }
        }
        else if (GM->CylinderMesh)
        {
            UMaterialInterface* RotorMat = GM->GetMilContainerMaterial() ? GM->GetMilContainerMaterial() : GM->BaseMaterial.Get();
            UMaterialInstanceDynamic* DarkRotorMID = nullptr;
            if (RotorMat)
            {
                DarkRotorMID = UMaterialInstanceDynamic::Create(RotorMat, this);
                if (DarkRotorMID)
                {
                    DarkRotorMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.06f, 0.07f, 0.07f, 1.f));
                    DarkRotorMID->SetVectorParameterValue(TEXT("FactionColor"), FLinearColor(0.06f, 0.07f, 0.07f, 1.f));
                    DarkRotorMID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.85f);
                }
            }

            // Compact rotor mast cap
            {
                UStaticMeshComponent* Hub = NewObject<UStaticMeshComponent>(this);
                Hub->SetupAttachment(RotorPivot);
                Hub->SetStaticMesh(GM->CylinderMesh);
                Hub->SetRelativeScale3D(FVector(0.24f, 0.24f, 0.14f));
                Hub->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Hub->CastShadow = false;
                Hub->SetReceivesDecals(false);
                if (DarkRotorMID) Hub->SetMaterial(0, DarkRotorMID);
                Hub->RegisterComponent();
                CompoundProps.Add(Hub);
            }

            // Ultra-thin dark swept rotor blades fallback
            if (GM->CubeMesh)
            {
                for (int32 b = 0; b < 2; ++b)
                {
                    UStaticMeshComponent* Blade = NewObject<UStaticMeshComponent>(this);
                    Blade->SetupAttachment(RotorPivot);
                    Blade->SetStaticMesh(GM->CubeMesh);
                    Blade->SetRelativeRotation(FRotator(0.f, b * 90.f, 0.f));
                    Blade->SetRelativeScale3D(FVector(Span, 0.055f, 0.025f));
                    Blade->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    Blade->CastShadow = false;
                    Blade->SetReceivesDecals(false);
                    if (DarkRotorMID) Blade->SetMaterial(0, DarkRotorMID);
                    Blade->RegisterComponent();
                    CompoundProps.Add(Blade);
                }
            }

            // Small spinning tail rotor fallback
            if (GM->CubeMesh)
            {
                TailRotorPivot = NewObject<USceneComponent>(this);
                TailRotorPivot->SetupAttachment(ModelPivot);
                TailRotorPivot->SetRelativeLocation(FVector(-VisualRadius * 0.84f, 14.f, TailRotorZ));
                TailRotorPivot->RegisterComponent();

                const float TailSpan = FMath::Clamp(Span * 0.22f, 0.9f, 1.8f);
                for (int32 tb = 0; tb < 2; ++tb)
                {
                    UStaticMeshComponent* TBlade = NewObject<UStaticMeshComponent>(this);
                    TBlade->SetupAttachment(TailRotorPivot);
                    TBlade->SetStaticMesh(GM->CubeMesh);
                    TBlade->SetRelativeRotation(FRotator(tb * 90.f, 0.f, 0.f));
                    TBlade->SetRelativeScale3D(FVector(TailSpan, 0.020f, 0.040f));
                    TBlade->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    TBlade->CastShadow = false;
                    TBlade->SetReceivesDecals(false);
                    if (DarkRotorMID) TBlade->SetMaterial(0, DarkRotorMID);
                    TBlade->RegisterComponent();
                    CompoundProps.Add(TBlade);
                }
            }
        }

        // Thin translucent spinning rotor-blur disc using TacticalRingMaterial for authentic high-RPM shimmer
        if (GM->PlaneMesh && GM->GetTacticalRingMaterial())
        {
            UStaticMeshComponent* BlurDisc = NewObject<UStaticMeshComponent>(this);
            BlurDisc->SetupAttachment(RotorPivot);
            BlurDisc->SetStaticMesh(GM->PlaneMesh);
            BlurDisc->SetRelativeLocation(FVector(0.f, 0.f, 2.f));
            BlurDisc->SetRelativeScale3D(FVector(Span * 1.02f, Span * 1.02f, 1.f));
            BlurDisc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            BlurDisc->CastShadow = false;
            BlurDisc->SetReceivesDecals(false);
            if (UMaterialInstanceDynamic* DiscMID = UMaterialInstanceDynamic::Create(GM->GetTacticalRingMaterial(), this))
            {
                DiscMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.10f, 0.11f, 0.12f, 0.26f));
                BlurDisc->SetMaterial(0, DiscMID);
            }
            BlurDisc->RegisterComponent();
            CompoundProps.Add(BlurDisc);
        }
    }
    // 3d. Drones use their own modeled dark EO/IR gimbal turrets (zero floating glowing orange SphereMesh orbs or MuzzleLights!)
    else if (IsDroneAircraft())
    {
        DroneSensorComp = nullptr;
        DroneSensorMID = nullptr;
        MuzzleLight = nullptr;
    }
    // 3e. Cycle-5 Supersonic Fighter Jet Twin Afterburner Plumes (additive glowing exhaust cones at rear nozzles; omit on HeavyBomber_HD & Airlift_HD)
    else if (Def.Category == EWW3Category::Aircraft && IsJetAircraft() && !bResolvedCycle7HeavyBomberHD && !bResolvedCycle8AirliftHD && Def.Cls != TEXT("heli") && Def.Cls != TEXT("drone") && GM)
    {
        UStaticMesh* ExhaustMesh = GM->ResolveMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_RocketExhaustCone"), NAME_None);
        if (!ExhaustMesh)
        {
            ExhaustMesh = GM->ResolveMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_RocketExhaustCone/StaticMeshes/SM_WW3_RocketExhaustCone"), NAME_None);
        }
        const bool bUsedEngineCone = (ExhaustMesh == nullptr);
        if (!ExhaustMesh)
        {
            ExhaustMesh = GM->ConeMesh;
        }

        if (ExhaustMesh)
        {
            const FVector ExSz = ExhaustMesh->GetBounds().GetBox().GetSize();
            const float EX = FMath::Max<float>(static_cast<float>(ExSz.X), 1.f);
            const float EY = FMath::Max<float>(static_cast<float>(ExSz.Y), 1.f);
            const float EZ = FMath::Max<float>(static_cast<float>(ExSz.Z), 1.f);
            JetAfterburnerMeshMaxAxis = FMath::Max3(EX, EY, EZ);

            FRotator ExhaustRelRot = FRotator::ZeroRotator;
            if (bUsedEngineCone || (EZ > EX * 1.05f && EZ > EY * 1.05f))
            {
                JetAfterburnerLongAxis = 2;
                ExhaustRelRot = FRotator(90.f, 0.f, 0.f);
            }
            else if (EY > EX * 1.05f && EY >= EZ)
            {
                JetAfterburnerLongAxis = 1;
                ExhaustRelRot = FRotator(0.f, 90.f, 0.f);
            }
            else
            {
                JetAfterburnerLongAxis = 0;
                ExhaustRelRot = FRotator(0.f, 180.f, 0.f);
            }

            JetAfterburnerBaseLenUU = FMath::Clamp(VisualRadius * 0.56f, 220.f, 440.f);
            JetAfterburnerBaseRadUU = FMath::Clamp(VisualRadius * 0.088f, 34.f, 68.f);

            if (UMaterialInterface* ExhaustBaseMat = GetCachedJetAfterburnerMaterial(GM))
            {
                JetAfterburnerMID = UMaterialInstanceDynamic::Create(ExhaustBaseMat, this);
                if (JetAfterburnerMID)
                {
                    JetAfterburnerMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.0f, 0.66f, 0.24f, 1.0f));
                    JetAfterburnerMID->SetVectorParameterValue(TEXT("FlameColor"), FLinearColor(0.36f, 0.68f, 1.0f, 1.0f));
                    JetAfterburnerMID->SetScalarParameterValue(TEXT("EmissiveBoost"), 11.5f);
                }
            }

            const float ActualScaledTopZ = HeightZ * UniformScale;
            const float NozzleX = -VisualRadius * 0.92f;
            const float NozzleY = VisualRadius * 0.11f;
            const float NozzleZ = FMath::Clamp(ActualScaledTopZ * 0.42f, 24.f, VisualHeight * 0.68f);

            auto SpawnAfterburnerNozzle = [&](const TCHAR* CompName, float SideSign) -> UStaticMeshComponent*
            {
                UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, CompName);
                Comp->SetupAttachment(ModelPivot);
                Comp->SetStaticMesh(ExhaustMesh);
                Comp->SetRelativeLocation(FVector(NozzleX, SideSign * NozzleY, NozzleZ));
                Comp->SetRelativeRotation(ExhaustRelRot);
                Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Comp->SetGenerateOverlapEvents(false);
                Comp->CastShadow = false;
                Comp->SetCanEverAffectNavigation(false);
                Comp->SetReceivesDecals(false);
                if (JetAfterburnerMID)
                {
                    Comp->SetMaterial(0, JetAfterburnerMID);
                }
                Comp->RegisterComponent();
                return Comp;
            };

            JetAfterburnerComp  = SpawnAfterburnerNozzle(TEXT("JetAfterburnerComp"), -1.f);
            JetAfterburnerCompR = SpawnAfterburnerNozzle(TEXT("JetAfterburnerCompR"), 1.f);
            UpdateJetAfterburnerPlumes(0.f, 0.50f);
        }
    }

    // 4. Sleek CoH3 ground selection ring (tight footprint-hugging scale, muted emerald/gold opacity) + directional cover ring
    const bool bAuthoredRingTone = (GM && GM->bIsAuthoredMap);
    const float SelAlpha = bAuthoredRingTone ? 0.42f : 0.62f;
    FactionRingColor = (Team == 0)
        ? (Def.IsForceCommanderUnit() ? FLinearColor(0.86f, 0.72f, 0.24f, SelAlpha) : FLinearColor(0.18f, 0.78f, 0.42f, SelAlpha))
        : FLinearColor(0.76f, 0.20f, 0.16f, SelAlpha);
    if (GM && GM->PlaneMesh)
    {
        SelectRing->SetStaticMesh(GM->PlaneMesh);
        SelectRing->SetRelativeLocation(FVector(0.f, 0.f, 8.f));
        const float RingScaleMult = bAuthoredRingTone ? 0.92f : 1.0f;
        const float RingDim = ((Def.Category == EWW3Category::Infantry)
            ? ((VisualRadius * 1.15f) / 100.f)
            : ((Def.Category == EWW3Category::Vehicle) ? ((VisualRadius * 1.24f) / 100.f) : ((VisualRadius * 1.35f) / 100.f))) * RingScaleMult;
        SelectRing->SetRelativeScale3D(FVector(RingDim, RingDim, 1.f));
        if (UMaterialInterface* RingMat = GM->GetTacticalRingMaterial())
        {
            RingMID = UMaterialInstanceDynamic::Create(RingMat, this);
            RingMID->SetVectorParameterValue(TEXT("Color"), FactionRingColor);
            SelectRing->SetMaterial(0, RingMID);

            CoverRing->SetStaticMesh(GM->PlaneMesh);
            CoverRing->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
            const float CovDim = (VisualRadius * (bAuthoredRingTone ? 0.96f : 1.05f)) / 100.f;
            CoverRing->SetRelativeScale3D(FVector(CovDim, CovDim, 1.f));
            CoverRingMID = UMaterialInstanceDynamic::Create(RingMat, this);
            CoverRingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.88f, 0.74f, 0.20f, bAuthoredRingTone ? 0.34f : 0.54f));
            CoverRing->SetMaterial(0, CoverRingMID);
        }
        SelectRing->SetVisibility(false);
        CoverRing->SetVisibility(false);
    }

    // 4b. Cycle 9 CoH3 / Zero Hour Authoritative Brass-Gold Commander Aura Ring (Hero / 3D Bloc Commander units only, zero-GC & headless guarded)
    if (IsHeroUnit() && !LeaderAuraRing && GM && GM->PlaneMesh && GM->GetTacticalRingMaterial() && FApp::CanEverRender())
    {
        LeaderAuraRing = NewObject<UStaticMeshComponent>(this, TEXT("LeaderAuraRing"));
        LeaderAuraRing->SetupAttachment(Root);
        LeaderAuraRing->SetStaticMesh(GM->PlaneMesh);
        LeaderAuraRing->SetRelativeLocation(FVector(0.f, 0.f, 4.f));
        const float AuraDim = (FMath::Max(VisualRadius, 92.f) * (bAuthoredRingTone ? 1.18f : 1.42f)) / 100.f;
        LeaderAuraRing->SetRelativeScale3D(FVector(AuraDim, AuraDim, 1.f));
        LeaderAuraRing->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        LeaderAuraRing->SetGenerateOverlapEvents(false);
        LeaderAuraRing->CastShadow = false;
        LeaderAuraRing->SetCanEverAffectNavigation(false);
        LeaderAuraRing->SetReceivesDecals(false);
        if (UMaterialInterface* RingMat = GM->GetTacticalRingMaterial())
        {
            LeaderAuraMID = UMaterialInstanceDynamic::Create(RingMat, this);
            if (LeaderAuraMID)
            {
                const FLinearColor AuraCol = (Team == 0)
                    ? FLinearColor(0.86f, 0.68f, 0.22f, bAuthoredRingTone ? 0.32f : 0.72f)
                    : FLinearColor(0.72f, 0.22f, 0.14f, bAuthoredRingTone ? 0.30f : 0.68f);
                LeaderAuraMID->SetVectorParameterValue(TEXT("Color"), AuraCol);
                LeaderAuraRing->SetMaterial(0, LeaderAuraMID);
            }
        }
        LeaderAuraRing->RegisterComponent();
        LeaderAuraRing->SetVisibility(true);
        LeaderAuraYawDeg = 0.f;
    }
}

int32 AWW3Entity::GetAliveSquadMembers() const
{
    if (Def.Category != EWW3Category::Infantry || Def.IsSingleModelInfantry()) return IsAlive() ? 1 : 0;
    return FMath::Clamp(FMath::CeilToInt(GetHealthRatio() * 4.f), 1, 4);
}

void AWW3Entity::UpdateJetAfterburnerPlumes(float TimeSec, float AirSpeedNorm, bool bFullAfterburner)
{
    if (!JetAfterburnerComp) return;
    const float UnitPhase = static_cast<float>(GetUniqueID()) * 1.37f;
    const float ClampedSpd = FMath::Clamp(AirSpeedNorm, 0.20f, 1.25f);
    const float ThrustAlpha = FMath::Clamp((ClampedSpd - 0.20f) / 1.05f, 0.f, 1.f);
    // Gate afterburner brightness & length on attack run / climbout / high-G bank (>20 deg) / breakaway vs gentle cruise!
    const float BaseAxial = bFullAfterburner
        ? FMath::Lerp(1.10f, 1.62f, ThrustAlpha)
        : FMath::Lerp(0.24f, 0.48f, ThrustAlpha);
    const float RadBoost = bFullAfterburner ? 1.08f : 0.72f;
    if (JetAfterburnerMID)
    {
        JetAfterburnerMID->SetScalarParameterValue(TEXT("EmissiveBoost"), bFullAfterburner ? 15.5f : 3.2f);
        JetAfterburnerMID->SetVectorParameterValue(
            TEXT("Color"),
            bFullAfterburner ? FLinearColor(1.0f, 0.68f, 0.26f, 1.0f) : FLinearColor(0.55f, 0.36f, 0.16f, 1.0f));
    }
    const float AxisDiv = FMath::Max(1.f, JetAfterburnerMeshMaxAxis);

    auto ApplyNozzleScale = [&](UStaticMeshComponent* Comp, float PhaseOffset)
    {
        if (!Comp) return;
        const float Flicker = bFullAfterburner
            ? (0.86f
                + 0.26f * FMath::Sin(TimeSec * 68.f + UnitPhase + PhaseOffset)
                + 0.12f * FMath::Cos(TimeSec * 105.f + UnitPhase * 1.4f + PhaseOffset))
            : (0.92f
                + 0.08f * FMath::Sin(TimeSec * 36.f + UnitPhase + PhaseOffset));
        const float LenScale = (JetAfterburnerBaseLenUU * BaseAxial * Flicker) / AxisDiv;
        const float RadScale = (JetAfterburnerBaseRadUU * RadBoost * (0.86f + 0.18f * ThrustAlpha) * (0.90f + 0.10f * Flicker)) / AxisDiv;
        const FVector PlumeScale = (JetAfterburnerLongAxis == 2)
            ? FVector(RadScale, RadScale, LenScale)
            : ((JetAfterburnerLongAxis == 1) ? FVector(RadScale, LenScale, RadScale) : FVector(LenScale, RadScale, RadScale));
        Comp->SetRelativeScale3D(PlumeScale);
    };

    ApplyNozzleScale(JetAfterburnerComp, 0.f);
    ApplyNozzleScale(JetAfterburnerCompR, 1.9f);
}

void AWW3Entity::UpdateDeathCollapse(float Dt)
{
    DeathCollapseTimer += Dt;
    const int32 NumPiv = FMath::Min(SquadPivots.Num(), 4);
    UWorld* W = GetWorld();
    UWW3InfantryVisualSubsystem* InfSys = (InfantryVisualHandles.Num() > 0 && W) ? W->GetSubsystem<UWW3InfantryVisualSubsystem>() : nullptr;
    // Smooth 0.45s topple onto terrain Z, then linger naturally on dirt, sinking gently in final 0.5s
    const float SinkZ = (DeathCollapseTimer > 2.9f) ? -((DeathCollapseTimer - 2.9f) * 32.f) : 0.f;
    for (int32 i = 0; i < NumPiv; ++i)
    {
        USceneComponent* Piv = SquadPivots[i];
        if (!Piv) continue;
        Piv->SetVisibility(true, true);
        const bool bHasSkel = InfantryVisualHandles.IsValidIndex(i) && InfantryVisualHandles[i] != INDEX_NONE;
        if (bHasSkel)
        {
            if (InfSys)
            {
                InfSys->UpdateSoldierState(InfantryVisualHandles[i], 0.f, 0.f, false, false, true, i, false, LastMemberHitDir[i]);
            }
            const float SettleZ = SoldierGroundOffsetZ[i] + SinkZ;
            Piv->SetRelativeScale3D(FVector(BaseSquadScales[i]));
            Piv->SetRelativeLocation(BaseSquadOffsets[i] + FVector(SoldierLagOffset[i].X, SoldierLagOffset[i].Y, SettleZ));
            Piv->SetRelativeRotation(FRotator(0.f, SoldierYawDeg[i], 0.f));
            continue;
        }
        SoldierCollapseAlpha[i] = FMath::Min(1.f, SoldierCollapseAlpha[i] + Dt / 0.45f);
        const float T = FMath::InterpEaseIn(0.f, 1.f, SoldierCollapseAlpha[i], 2.2f);
        const float FallPitch = FMath::Lerp(SoldierPitchDeg[i], SoldierFallPitchSign[i] * 84.f, T);
        const float FallRoll  = FMath::Lerp(SoldierRollDeg[i], SoldierFallRollSign[i] * 22.f, T);
        const float SettleZ   = SoldierGroundOffsetZ[i] + FMath::Lerp(SoldierPostureZ[i], -12.f, T) + SinkZ;
        Piv->SetRelativeScale3D(FVector(BaseSquadScales[i]));
        Piv->SetRelativeLocation(BaseSquadOffsets[i] + FVector(SoldierLagOffset[i].X, SoldierLagOffset[i].Y, SettleZ));
        Piv->SetRelativeRotation(FRotator(FallPitch, SoldierYawDeg[i], FallRoll));
    }
}

void AWW3Entity::UpdateSquadAndPostureVisuals(float Dt)
{
    RecoilAlpha = FMath::Max(0.f, RecoilAlpha - Dt * 4.8f);
    TurretRecoilAlpha = FMath::Max(0.f, TurretRecoilAlpha - Dt * 5.2f);
    FireRecoilTimer = FMath::Max(0.f, FireRecoilTimer - Dt);
    UWorld* W = GetWorld();

    if (Def.Category == EWW3Category::Infantry && SquadPivots.Num() > 0)
    {
        if (bInGarrison)
        {
            if (CoverRing) CoverRing->SetVisibility(false);
            return;
        }

        const float ClampedDt = FMath::Clamp(Dt, 0.001f, 0.05f);
        const int32 NumPiv = FMath::Min(SquadPivots.Num(), 4);
        const int32 AliveCount = Def.IsSingleModelInfantry() ? (IsAlive() ? 1 : 0) : GetAliveSquadMembers();

        // Keep per-member dead flags synchronized if a medic/hospital heals a squad back up
        if (!Def.IsSingleModelInfantry())
        {
            int32 FlaggedAlive = 0;
            for (int32 m = 0; m < NumPiv; ++m)
            {
                if (!bMemberDead[m]) ++FlaggedAlive;
            }
            for (int32 m = 0; m < NumPiv && FlaggedAlive < AliveCount; ++m)
            {
                if (bMemberDead[m])
                {
                    bMemberDead[m] = false;
                    LastMemberHitDir[m] = FVector::ZeroVector;
                    ++FlaggedAlive;
                }
            }
        }

        // Smoothly snap members to cover slots when stationary near cover, or reform wedge when moving
        if (!Def.IsSingleModelInfantry())
        {
            for (int32 s = 0; s < NumPiv; ++s)
            {
                const FVector GoalOffset = bHasCoverSnapSlots ? CoverSnapLocalOffsets[s] : DefaultSquadOffsets[s];
                BaseSquadOffsets[s] = FMath::VInterpTo(BaseSquadOffsets[s], GoalOffset, ClampedDt, 7.5f);
            }
        }
        if (AliveCount < LastAliveMembers && GM)
        {
            const int32 FallenIdx = FMath::Clamp(LastAliveMembers - 1, 0, NumPiv - 1);
            if (SquadPivots.IsValidIndex(FallenIdx) && SquadPivots[FallenIdx])
            {
                const FVector FallenDustPos = SquadPivots[FallenIdx]->GetComponentLocation() + FVector(0.f, 0.f, 18.f);
                if (UWW3VfxDirector* VfxDir = W ? W->GetSubsystem<UWW3VfxDirector>() : nullptr)
                {
                    VfxDir->SpawnDustPuff(FallenDustPos, 52.f, 0.85f, GM->GetBiomeDustTint());
                }
                else if (UWW3VFXSubsystem* VfxSys = W ? W->GetSubsystem<UWW3VFXSubsystem>() : nullptr; VfxSys && VfxSys->GetLoadedSystemCount() > 0)
                {
                    VfxSys->SpawnVehicleDust(FallenDustPos, 0.42f);
                }
                else
                {
                    GM->SpawnDustPuff(FallenDustPos, 46.f, 0.75f);
                }
            }
            LastAliveMembers = AliveCount;
        }

        // Compute actor-local movement delta AND true frame movement velocity (including HardPush separation) to eliminate foot-sliding!
        const FVector CurActorLoc = GetActorLocation();
        FVector LocalMoveDelta = FVector::ZeroVector;
        FVector2D MeasuredFrameVel2D = CurrentVel2D;
        if (bHasPrevActorLoc)
        {
            const FVector WorldDelta = CurActorLoc - PrevActorLoc;
            if (WorldDelta.SizeSquared2D() < FMath::Square(400.f))
            {
                LocalMoveDelta = GetActorQuat().UnrotateVector(WorldDelta);
                MeasuredFrameVel2D = FVector2D(
                    static_cast<float>(WorldDelta.X) / ClampedDt,
                    static_cast<float>(WorldDelta.Y) / ClampedDt);
            }
            else
            {
                BaseZ = static_cast<float>(CurActorLoc.Z);
                SoldierGroundTraceTimer = 0.f;
            }
        }
        PrevActorLoc = CurActorLoc;
        bHasPrevActorLoc = true;
        SmoothedInfantryVel2D = FMath::Vector2DInterpTo(SmoothedInfantryVel2D, MeasuredFrameVel2D, ClampedDt, 16.f);
        if (SmoothedInfantryVel2D.SizeSquared() < 16.f && CurrentVel2D.SizeSquared() < 16.f)
        {
            SmoothedInfantryVel2D = FVector2D::ZeroVector;
        }

        // Wave 5 role silhouette meshes animate purely via SceneComponent transform (zero SetStaticMesh proxy rebuilds!).
        const bool bUsingWave5RoleSilhouette =
            SoldierArchetypeKey.IsNone() ||
            (SquadMeshComps.Num() > 0 && SquadMeshComps[0] && IsWave5RoleSilhouetteMesh(SquadMeshComps[0]->GetStaticMesh()));

        // Cached O(1) articulated rifle-armed pose lookup ONLY for legacy pose-swapped sol_* meshes
        const FSoldierPoseSet* PoseSet = (!bUsingWave5RoleSilhouette && GM && !SoldierArchetypeKey.IsNone())
            ? GSoldierPoseCache.GetOrResolve(GM, SoldierArchetypeKey, Def.MeshKey)
            : nullptr;
        const bool bHasArticulatedRun    = PoseSet && PoseSet->bHasArticulatedRun;
        const bool bHasArticulatedCrouch = PoseSet && PoseSet->bHasArticulatedCrouch;
        const bool bHasArticulatedIdle   = PoseSet && PoseSet->bHasArticulatedIdle;

        // Fast bilinear per-soldier terrain height conformance via NavGrid (zero physics raycasts; falls back ONLY if NavGrid unbuilt!)
        SoldierGroundTraceTimer -= Dt;
        if (SoldierGroundTraceTimer <= 0.f && W)
        {
            SoldierGroundTraceTimer = bIsCurrentlyMoving ? 0.14f : 0.45f;
            const FTransform ActorXf = GetActorTransform();
            const float RefActorZ = static_cast<float>(CurActorLoc.Z);
            const UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>();
            if (PathSys && PathSys->IsGridBuilt())
            {
                for (int32 s = 0; s < NumPiv; ++s)
                {
                    const FVector WorldPt = ActorXf.TransformPosition(BaseSquadOffsets[s] + FVector(SoldierLagOffset[s].X, SoldierLagOffset[s].Y, 0.f));
                    const float SampleZ = PathSys->SampleTerrainHeightZ(WorldPt, true);
                    SoldierTargetGroundZ[s] = FMath::Clamp(SampleZ - RefActorZ, -90.f, 90.f);
                }
            }
            else
            {
                FCollisionQueryParams SQP(SCENE_QUERY_STAT(WW3SoldierGround), false);
                SQP.AddIgnoredActor(this);
                const FCollisionObjectQueryParams ObjParams(ECC_WorldStatic);
                for (int32 s = 0; s < NumPiv; ++s)
                {
                    const FVector WorldPt = ActorXf.TransformPosition(BaseSquadOffsets[s] + FVector(SoldierLagOffset[s].X, SoldierLagOffset[s].Y, 0.f));
                    FHitResult SHit;
                    if (W->LineTraceSingleByObjectType(SHit, FVector(WorldPt.X, WorldPt.Y, RefActorZ + 320.f), FVector(WorldPt.X, WorldPt.Y, RefActorZ - 320.f), ObjParams, SQP))
                    {
                        SoldierTargetGroundZ[s] = FMath::Clamp(static_cast<float>(SHit.ImpactPoint.Z) - RefActorZ, -90.f, 90.f);
                    }
                }
            }
        }

        const float Speed2D = static_cast<float>(SmoothedInfantryVel2D.Size());
        const bool bSoldierMoving = (Speed2D > 16.f);
        const bool bInCoverNow = bHasCoverSnapSlots || (CurrentCover != EWW3CoverLevel::None) || bInDugout;
        const bool bCrouched = bInCoverNow || IsSuppressed() || (Stance == EWW3TacticalStance::Ambush);
        const bool bPinnedNow = IsPinned();
        const float MaxSpdRef = FMath::Max(90.f, Def.Speed * (GM ? GM->UUPerSimPx : 10.f));
        const float SpeedFrac = bSoldierMoving ? FMath::Clamp(Speed2D / MaxSpdRef, 0.15f, 1.0f) : 0.f;
        const float Cadence = bSoldierMoving ? FMath::Clamp(Speed2D / 135.f, 0.45f, 2.4f) : 0.f;
        AnimPhase += Dt * (bSoldierMoving ? (Cadence * 5.4f) : 1.85f);

        // Detect team leader ability activation so 3D real-figure Leaders perform an authoritative command gesture lean!
        if (IsHeroUnit())
        {
            if (LeaderCommandGestureTimer > 0.f)
            {
                LeaderCommandGestureTimer = FMath::Max(0.f, LeaderCommandGestureTimer - ClampedDt);
            }
            if (GM)
            {
                if (const FWW3TeamState* TeamSt = GM->GetTeamConst(Team))
                {
                    if (TeamSt->LeaderAbilityCooldown > LastObservedLeaderCooldown + 2.f)
                    {
                        LeaderCommandGestureTimer = 1.65f;
                    }
                    LastObservedLeaderCooldown = TeamSt->LeaderAbilityCooldown;
                }
            }
        }

        // Periodic infantry footstep foley on moving squads near the active camera
        if (bSoldierMoving && W && FApp::CanEverRender())
        {
            InfantryFootstepTimer -= ClampedDt;
            if (InfantryFootstepTimer <= 0.f)
            {
                const float StepScale = FMath::Clamp(Speed2D / 165.f, 0.45f, 1.85f);
                InfantryFootstepTimer = FMath::Clamp(0.42f / StepScale, 0.22f, 0.58f) * FMath::FRandRange(0.90f, 1.12f);
                if (APlayerController* PC = W->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
                {
                    const FVector CamLoc = PC->PlayerCameraManager->GetCameraLocation();
                    if (FVector::DistSquared(CamLoc, CurActorLoc) < FMath::Square(3200.f))
                    {
                        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                        {
                            const float StepVol = FMath::Clamp(0.28f + 0.22f * SpeedFrac, 0.26f, 0.50f);
                            Aud->PlayInfantryFootstep(CurActorLoc, StepVol);
                        }
                    }
                }
            }
        }
        else
        {
            InfantryFootstepTimer = FMath::Min(InfantryFootstepTimer, 0.12f);
        }

        // Ground Cover-Status Ring feedback (Yellow=Light, Green=Heavy, Cyan=Dugout, Red=Exposed under fire / moving in open)
        if (CoverRing && CoverRingMID)
        {
            const bool bRecentlyHit = (W && (W->GetTimeSeconds() - LastHitTime) < 3.5f);
            const bool bShowExposed = (CurrentCover == EWW3CoverLevel::None && !bInDugout && (IsSuppressed() || (bSoldierMoving && bRecentlyHit)));
            const bool bShowCov = (CurrentCover != EWW3CoverLevel::None || bInDugout || bShowExposed);
            CoverRing->SetVisibility(bShowCov);
            if (bShowCov)
            {
                const float CovAlphaScale = (GM && GM->bIsAuthoredMap) ? 0.58f : 1.0f;
                FLinearColor CovCol(0.92f, 0.78f, 0.18f, 0.56f * CovAlphaScale);
                if (bInDugout || CurrentCover == EWW3CoverLevel::Dugout) CovCol = FLinearColor(0.24f, 0.78f, 0.92f, 0.62f * CovAlphaScale);
                else if (CurrentCover == EWW3CoverLevel::Heavy || CurrentCover == EWW3CoverLevel::Garrison) CovCol = FLinearColor(0.20f, 0.80f, 0.40f, 0.60f * CovAlphaScale);
                else if (bShowExposed) CovCol = FLinearColor(0.80f, 0.18f, 0.14f, 0.50f * CovAlphaScale);
                CoverRingMID->SetVectorParameterValue(TEXT("Color"), CovCol);
            }
        }

        AWW3Entity* AimTarget = AttackTarget.Get();
        const bool bEngaging = (AimTarget && AimTarget->IsAlive());
        const float ActorYaw = static_cast<float>(GetActorRotation().Yaw);

        UWW3InfantryVisualSubsystem* InfSys = (InfantryVisualHandles.Num() > 0 && W) ? W->GetSubsystem<UWW3InfantryVisualSubsystem>() : nullptr;
        const FVector WorldVel3D(static_cast<float>(SmoothedInfantryVel2D.X), static_cast<float>(SmoothedInfantryVel2D.Y), 0.f);
        const FVector LocalVel3D = GetActorQuat().UnrotateVector(WorldVel3D);
        const float LocalMoveAngleDeg = (Speed2D > 14.f) ? static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(LocalVel3D.Y), static_cast<float>(LocalVel3D.X)))) : 0.f;

        for (int32 i = 0; i < NumPiv; ++i)
        {
            USceneComponent* Piv = SquadPivots[i];
            if (!Piv) continue;

            SoldierGroundOffsetZ[i] = FMath::FInterpTo(SoldierGroundOffsetZ[i], SoldierTargetGroundZ[i], ClampedDt, 10.f);
            SoldierRecoilAlpha[i]   = FMath::Max(0.f, SoldierRecoilAlpha[i] - ClampedDt * 6.5f);

            const int32 SkelHandle = InfantryVisualHandles.IsValidIndex(i) ? InfantryVisualHandles[i] : INDEX_NONE;
            const bool bHasSkel = (SkelHandle != INDEX_NONE);
            const bool bUseSkeletal = (InfSys != nullptr && bHasSkel);

            // Individual fallen casualty: play real Mannequin directional death anim on ACTUAL struck squad member!
            const bool bThisMemberDead = Def.IsSingleModelInfantry()
                ? (!IsAlive())
                : (bMemberDead[i] || i >= AliveCount);
            if (bThisMemberDead)
            {
                Piv->SetVisibility(true, true);
                if (bHasSkel)
                {
                    if (InfSys)
                    {
                        InfSys->UpdateSoldierState(SkelHandle, 0.f, 0.f, false, false, true, i, false, LastMemberHitDir[i]);
                    }
                    Piv->SetRelativeScale3D(FVector(BaseSquadScales[i]));
                    Piv->SetRelativeLocation(BaseSquadOffsets[i] + FVector(SoldierLagOffset[i].X, SoldierLagOffset[i].Y, SoldierGroundOffsetZ[i]));
                    Piv->SetRelativeRotation(FRotator(0.f, SoldierYawDeg[i], 0.f));
                    continue;
                }
                SoldierCollapseAlpha[i] = FMath::Min(1.f, SoldierCollapseAlpha[i] + ClampedDt / 0.45f);
                const float T = FMath::InterpEaseIn(0.f, 1.f, SoldierCollapseAlpha[i], 2.2f);
                const float FallPitch = FMath::Lerp(SoldierPitchDeg[i], SoldierFallPitchSign[i] * 84.f, T);
                const float FallRoll  = FMath::Lerp(SoldierRollDeg[i], SoldierFallRollSign[i] * 22.f, T);
                const float SettleZ   = SoldierGroundOffsetZ[i] + FMath::Lerp(SoldierPostureZ[i], -12.f, T);
                Piv->SetRelativeScale3D(FVector(BaseSquadScales[i]));
                Piv->SetRelativeLocation(BaseSquadOffsets[i] + FVector(SoldierLagOffset[i].X, SoldierLagOffset[i].Y, SettleZ));
                Piv->SetRelativeRotation(FRotator(FallPitch, SoldierYawDeg[i], FallRoll));
                continue;
            }

            Piv->SetVisibility(true, true);
            if (bUseSkeletal)
            {
                // Keep static fallback hidden while skeletal visual owns this soldier slot
                if (SquadMeshComps.IsValidIndex(i) && SquadMeshComps[i] && !SquadMeshComps[i]->bHiddenInGame)
                {
                    SquadMeshComps[i]->SetVisibility(false, false);
                    SquadMeshComps[i]->SetHiddenInGame(true, false);
                }
                // Compute movement direction relative to THIS soldier's actual facing so strafing/backpedaling while engaging drives 8-way Walk8/Jog8 blends!
                float SoldierMoveAngleDeg = LocalMoveAngleDeg;
                if (Speed2D > 14.f)
                {
                    const FVector SoldierLocalVel = FRotator(0.f, ActorYaw + SoldierYawDeg[i], 0.f).UnrotateVector(WorldVel3D);
                    SoldierMoveAngleDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(SoldierLocalVel.Y), static_cast<float>(SoldierLocalVel.X))));
                }
                InfSys->UpdateSoldierState(SkelHandle, Speed2D, SoldierMoveAngleDeg, bCrouched, bPinnedNow, false, i, bInCoverNow);
                float DesiredAimPitch = 0.f;
                if (bEngaging && AimTarget)
                {
                    const FVector ToAim = AimTarget->GetActorLocation() - Piv->GetComponentLocation();
                    const float Dist2D = FMath::Max(80.f, static_cast<float>(ToAim.Size2D()));
                    DesiredAimPitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(ToAim.Z), Dist2D)), -45.f, 60.f);
                }
                InfSys->SetSoldierAimPitch(SkelHandle, DesiredAimPitch);
            }
            Piv->SetRelativeScale3D(FVector(BaseSquadScales[i]));

            // Organic staggered fireteam spring offset (unique per-soldier stiffness 5.5..8.5)
            if (!Def.IsSingleModelInfantry())
            {
                SoldierLagOffset[i].X -= static_cast<float>(LocalMoveDelta.X) * 0.78f;
                SoldierLagOffset[i].Y -= static_cast<float>(LocalMoveDelta.Y) * 0.78f;
                SoldierLagOffset[i] = SoldierLagOffset[i].GetClampedToMaxSize(58.f);
                SoldierLagOffset[i] = FMath::Vector2DInterpTo(SoldierLagOffset[i], FVector2D::ZeroVector, ClampedDt, SoldierSpringStiffness[i]);
            }

            const float StridePhase = AnimPhase * BaseSquadFreqJitter[i] + BaseSquadPhaseOffsets[i];
            int32 DesiredPoseIdx = 0; // 0=Idle, 1..6=Run0..Run5, 7=Crouch
            float TargetPostureZ = 0.f;
            float TargetPitch    = 0.f;
            float TargetRoll     = 0.f;
            float TargetYaw      = bHasSkel ? (bSoldierMoving ? 0.f : BaseSquadYaws[i] * 0.35f) : BaseSquadYaws[i];

            if (!bHasSkel)
            {
                if (IsHeroUnit())
                {
                    // Dignified realistic body motion for all 22 real-figure Faction Leaders:
                    // upright breathing sway, natural head/torso command scan, purposeful marching stride bob & foot-plant tilt, and command gesture lean!
                    const float LeaderT = W ? static_cast<float>(W->GetTimeSeconds()) : AnimPhase;
                    if (bSoldierMoving)
                    {
                        TargetPostureZ = FMath::Abs(FMath::Sin(StridePhase * 0.85f)) * (3.8f * SpeedFrac);
                        TargetPitch    = FMath::Lerp(-2.5f, -6.5f, SpeedFrac);
                        TargetRoll     = FMath::Cos(StridePhase * 0.85f) * (3.2f * SpeedFrac);
                        TargetYaw      = FMath::Sin(StridePhase * 0.85f) * (3.8f * SpeedFrac);
                    }
                    else
                    {
                        const float CrouchBiasZ = bPinnedNow ? -10.f : (bCrouched ? -5.f : 0.f);
                        const float CrouchBiasP = bPinnedNow ? -14.f : (bCrouched ? -6.f : 0.f);
                        TargetPostureZ = CrouchBiasZ + FMath::Sin(LeaderT * 1.45f) * 1.1f;
                        TargetPitch    = CrouchBiasP + FMath::Sin(LeaderT * 1.45f) * 1.15f;
                        TargetRoll     = FMath::Sin(LeaderT * 0.72f + 0.6f) * 1.35f;
                        TargetYaw      = FMath::Sin(LeaderT * 0.42f) * 11.5f + FMath::Sin(LeaderT * 0.19f + 1.4f) * 5.0f;
                    }
                    if (LeaderCommandGestureTimer > 0.f)
                    {
                        const float GestureFrac = FMath::Clamp(LeaderCommandGestureTimer / 1.15f, 0.f, 1.f);
                        const float GestureBell = FMath::Sin(GestureFrac * PI);
                        TargetPitch    -= GestureBell * 6.5f;
                        TargetRoll     += GestureBell * 3.5f;
                        TargetPostureZ += GestureBell * 2.2f;
                    }
                }
                else if (bPinnedNow && !bSoldierMoving)
                {
                    // Grounded prone firing pose (-72 deg pitch resting flush on dirt with rifle forward)
                    DesiredPoseIdx = 0;
                    TargetPostureZ = -20.f;
                    TargetPitch    = -72.f;
                    TargetRoll     = FMath::Sin(StridePhase * 0.4f) * 2.0f;
                }
                else if (bSoldierMoving)
                {
                    // Real-time articulated 6-frame run stride driven at exact ground-speed cadence
                    const float NormCycle = FMath::Frac(StridePhase / 6.2831853f);
                    const int32 RunFrame = FMath::Clamp(FMath::FloorToInt(NormCycle * 6.f), 0, 5);
                    DesiredPoseIdx = 1 + RunFrame;

                    if (bHasArticulatedRun)
                    {
                        // Baked skeletal legs supply physical stride -> reduced BobZ (2.2 UU), -5 deg sprint lean, ±2.5 deg shoulder sway
                        const float BobZ = FMath::Abs(FMath::Sin(StridePhase)) * (2.2f * SpeedFrac);
                        TargetPostureZ = BobZ;
                        TargetPitch    = -5.0f * FMath::Lerp(0.65f, 1.0f, SpeedFrac) - (bCrouched ? 2.0f : 0.f);
                        TargetYaw      = BaseSquadYaws[i] * 0.25f + FMath::Sin(StridePhase) * (2.5f * SpeedFrac);
                        TargetRoll     = FMath::Cos(StridePhase) * (2.5f * SpeedFrac);
                    }
                    else
                    {
                        const float CrouchMoveSink = bCrouched ? -8.f : 0.f;
                        const float StrideBounce   = FMath::Abs(FMath::Sin(StridePhase)) * (6.5f * SpeedFrac) + FMath::Sin(StridePhase * 2.0f) * (1.0f * SpeedFrac);
                        TargetPostureZ = CrouchMoveSink + StrideBounce;
                        TargetPitch    = FMath::Lerp(-8.f, -14.f, SpeedFrac);
                        TargetYaw      = BaseSquadYaws[i] * 0.35f + FMath::Sin(StridePhase) * (7.5f * SpeedFrac);
                        TargetRoll     = FMath::Cos(StridePhase) * (3.5f * SpeedFrac);
                    }
                }
                else if (bCrouched)
                {
                    // True one-knee kneeling rifle aim (ZERO synthetic Z-sinking when articulated CrouchMesh is present!)
                    DesiredPoseIdx = 7;
                    if (bHasArticulatedCrouch)
                    {
                        TargetPostureZ = 0.f;
                        TargetPitch    = FMath::Sin(StridePhase * 0.50f) * 0.6f;
                        TargetRoll     = FMath::Cos(StridePhase * 0.42f) * 0.6f;
                        TargetYaw      = BaseSquadYaws[i] + FMath::Sin(StridePhase * 0.32f + i * 1.9f) * 8.0f;
                    }
                    else
                    {
                        TargetPostureZ = -16.f;
                        TargetPitch    = -12.f + FMath::Sin(StridePhase * 0.5f) * 1.2f;
                        TargetRoll     = FMath::Cos(StridePhase * 0.45f) * 1.4f;
                        TargetYaw      = BaseSquadYaws[i] + FMath::Sin(StridePhase * 0.32f + i * 1.9f) * 9.f;
                    }
                }
                else
                {
                    // Combat-ready idle stance: subtle ±0.6 deg breathing sway & ±8 deg alert ambient perimeter lookout
                    DesiredPoseIdx = 0;
                    TargetPostureZ = 0.f;
                    TargetPitch    = FMath::Sin(StridePhase * 0.52f) * 0.6f;
                    TargetRoll     = FMath::Cos(StridePhase * 0.41f) * 0.6f;
                    TargetYaw      = BaseSquadYaws[i] + FMath::Sin(StridePhase * 0.34f + i * 2.1f) * 8.0f;
                }
            }

            // Swap articulated StaticMesh ONLY for legacy pose-swapped sol_* meshes; Wave 5 role silhouettes use smooth transform bob/lean/recoil (zero proxy rebuilds!)
            if (!bUsingWave5RoleSilhouette && DesiredPoseIdx != SquadLastPoseIdx[i])
            {
                if (PoseSet && SquadMeshComps.IsValidIndex(i) && SquadMeshComps[i])
                {
                    UStaticMesh* DesiredMesh = nullptr;
                    float PoseMinZ = PoseSet->IdleMinZ;
                    if (DesiredPoseIdx == 7)
                    {
                        DesiredMesh = PoseSet->CrouchMesh.Get();
                        PoseMinZ = PoseSet->CrouchMinZ;
                    }
                    else if (DesiredPoseIdx >= 1 && DesiredPoseIdx <= 6)
                    {
                        DesiredMesh = PoseSet->RunMeshes[DesiredPoseIdx - 1].Get();
                        PoseMinZ = PoseSet->IdleMinZ;
                    }
                    else
                    {
                        DesiredMesh = PoseSet->IdleMesh.Get();
                        PoseMinZ = PoseSet->IdleMinZ;
                    }
                    if (DesiredMesh && SquadMeshComps[i]->GetStaticMesh() != DesiredMesh)
                    {
                        SquadMeshComps[i]->SetStaticMesh(DesiredMesh);
                        SquadMeshComps[i]->SetRelativeLocation(FVector(SoldierMeshBaseXY.X, SoldierMeshBaseXY.Y, -PoseMinZ * SoldierMeshScaleZ));
                    }
                }
                SquadLastPoseIdx[i] = DesiredPoseIdx;
            }

            // Crisp shoulder-aim tracking & weapon recoil kick when firing
            if (bEngaging)
            {
                const float DistToTarget = static_cast<float>(FVector::Dist2D(AimTarget->GetActorLocation(), CurActorLoc)) - AimTarget->GetSelectRadius();
                const bool bAimWhileMoving = !bSoldierMoving || (DistToTarget <= RangeUU() * 1.15f);
                if (bAimWhileMoving)
                {
                    const FVector PivWorld = Piv->GetComponentLocation();
                    const FVector ToTarget = (AimTarget->GetActorLocation() - PivWorld).GetSafeNormal2D();
                    if (!ToTarget.IsNearlyZero())
                    {
                        const float WorldAimYaw = static_cast<float>(ToTarget.Rotation().Yaw);
                        const float LocalAimYaw = FRotator::NormalizeAxis(WorldAimYaw - ActorYaw);
                        TargetYaw = LocalAimYaw + ((bHasSkel || bHasArticulatedIdle || bUsingWave5RoleSilhouette) ? 0.f : 12.f);
                    }
                }
                if (!bHasSkel && !IsHeroUnit() && !bPinnedNow && !bSoldierMoving)
                {
                    if (bCrouched)
                    {
                        TargetPitch = bHasArticulatedCrouch ? 0.f : -10.f;
                    }
                    else
                    {
                        TargetPitch = bHasArticulatedIdle ? -2.2f : -4.f;
                    }
                }
            }

            const float MyRecoil = FMath::Max(SoldierRecoilAlpha[i], RecoilAlpha * 0.35f);
            TargetPitch += MyRecoil * 9.5f;

            const float YawDelta = FRotator::NormalizeAxis(TargetYaw - SoldierYawDeg[i]);
            SoldierYawDeg[i]   = FRotator::NormalizeAxis(SoldierYawDeg[i] + YawDelta * FMath::Clamp(ClampedDt * 12.f, 0.f, 1.f));

            if (bHasSkel)
            {
                // Real skeletal animation drives stride/crouch/prone/recoil -> keep pivot 100% upright & flush on terrain (zero lean or crouch Z-sink!)
                SoldierPostureZ[i] = 0.f;
                SoldierPitchDeg[i] = 0.f;
                SoldierRollDeg[i]  = 0.f;
                Piv->SetRelativeLocation(BaseSquadOffsets[i] + FVector(SoldierLagOffset[i].X, SoldierLagOffset[i].Y, SoldierGroundOffsetZ[i]));
                Piv->SetRelativeRotation(FRotator(0.f, SoldierYawDeg[i], 0.f));
            }
            else
            {
                SoldierPostureZ[i] = FMath::FInterpTo(SoldierPostureZ[i], TargetPostureZ, ClampedDt, 11.f);
                SoldierPitchDeg[i] = FMath::FInterpTo(SoldierPitchDeg[i], TargetPitch, ClampedDt, 12.f);
                SoldierRollDeg[i]  = FMath::FInterpTo(SoldierRollDeg[i], TargetRoll, ClampedDt, 10.f);

                const float AimRad = FMath::DegreesToRadians(SoldierYawDeg[i]);
                const float RecoilX = -FMath::Cos(AimRad) * (MyRecoil * 5.8f);
                const float RecoilY = -FMath::Sin(AimRad) * (MyRecoil * 5.8f);
                Piv->SetRelativeLocation(BaseSquadOffsets[i] + FVector(SoldierLagOffset[i].X + RecoilX, SoldierLagOffset[i].Y + RecoilY, SoldierGroundOffsetZ[i] + SoldierPostureZ[i]));
                Piv->SetRelativeRotation(FRotator(SoldierPitchDeg[i], SoldierYawDeg[i], SoldierRollDeg[i]));
            }

            if (SkelParts.IsValidIndex(i) && SkelParts[i])
            {
                SkelParts[i]->SetPlayRate(bSoldierMoving ? 1.25f : (MyRecoil > 0.1f ? 0.65f : 0.18f));
            }
        }
    }
    else if (Def.Category == EWW3Category::Vehicle && ModelPivot)
    {
        // Hyper-Realistic 4-Point Spring-Damper Vehicle Suspension + Cannon Recoil + Turret Barrel Kickback + Engine Vibration!
        AnimPhase += Dt * FMath::Lerp(5.4f, 15.0f, FMath::Clamp(EngineThrottle, bIsCurrentlyMoving ? 0.65f : 0.f, 1.f));
        const float EngineHumZ = FMath::Sin(AnimPhase) * FMath::Lerp(0.45f, 1.65f, EngineThrottle);
        const float RecoilSlide = -RecoilAlpha * (bHasIndependentTurret ? 11.f : 26.f);
        // Cycle 6 & 7: Damped sinusoidal main-gun recoil pitch-up kick (+4.8 deg MBT / +6.2 deg 155mm SPG Howitzer!)
        const float RecoilDur = FMath::Max(0.10f, FireRecoilDuration);
        const float RecoilElapsed = FMath::Clamp(RecoilDur - FireRecoilTimer, 0.f, RecoilDur);
        const float RecoilDamp = bIsHeavySPGHowitzer ? 4.6f : 6.0f;
        const float RecoilFreq = bIsHeavySPGHowitzer ? 11.2f : 14.0f;
        const float FireKickPitchDeg = (FireRecoilTimer > 0.f)
            ? (FireRecoilKickDeg * FMath::Exp(-RecoilDamp * RecoilElapsed) * FMath::Sin(RecoilFreq * RecoilElapsed))
            : 0.f;
        ModelPivot->SetRelativeLocation(FVector(RecoilSlide, 0.f, EngineHumZ + Suspension.HeaveUU));
        ModelPivot->SetRelativeRotation(FRotator(
            FMath::Clamp(Suspension.PitchDeg + FireKickPitchDeg, -18.f, 18.f),
            0.f,
            FMath::Clamp(Suspension.RollDeg, -14.f, 14.f)));
        if (bHasIndependentTurret && TurretPivot)
        {
            if (bResolvedCohVehicle && GunPivot && GunMesh && GunMesh->GetStaticMesh())
            {
                // Separate Coh turret stays seated firmly on the ring; ONLY GunMesh slides back along -X on recoil!
                TurretPivot->SetRelativeRotation(FRotator(0.f, TurretYawDeg, 0.f));
                GunPivot->SetRelativeRotation(FRotator(CohGunPitchDeg, 0.f, 0.f));
                GunMesh->SetRelativeLocation(GunMeshBaseRelLoc + FVector(-TurretRecoilAlpha * 28.f, 0.f, 0.f));
            }
            else
            {
                const float TurretJumpPitch = TurretRecoilAlpha * 2.8f;
                TurretPivot->SetRelativeRotation(FRotator(TurretJumpPitch, TurretYawDeg, 0.f));
                if (TurretMesh)
                {
                    // Crisp axial barrel/turret recoil kickback along -X in TurretPivot space!
                    TurretMesh->SetRelativeLocation(TurretMeshBaseRelLoc + FVector(-TurretRecoilAlpha * 28.f, 0.f, 0.f));
                }
            }
        }
        // Wave A Coh wheels spin/steer + differential track belt UV scroll + HP DamageScorch ramp
        if (bResolvedCohVehicle && Dt > KINDA_SMALL_NUMBER)
        {
            const FVector2D Fwd2DV(GetActorForwardVector().X, GetActorForwardVector().Y);
            const float FwdSpd = static_cast<float>(FVector2D::DotProduct(CurrentVel2D, Fwd2DV.GetSafeNormal()));
            const float CurYaw = static_cast<float>(GetActorRotation().Yaw);
            const float YawRateDeg = FRotator::NormalizeAxis(CurYaw - CohLastYawDeg) / FMath::Clamp(Dt, 0.005f, 0.1f);
            CohLastYawDeg = CurYaw;
            const float YawRateRad = FMath::DegreesToRadians(YawRateDeg);

            if (bCohTrackedVehicle)
            {
                // UE left-handed +Z up: +Yaw turns right, so Left (-Y) track advances faster
                const float LeftSpd = FwdSpd + YawRateRad * CohTrackHalfGaugeCm;
                const float RightSpd = FwdSpd - YawRateRad * CohTrackHalfGaugeCm;
                CohTrackScrollL = FMath::Fmod(CohTrackScrollL + (LeftSpd * Dt) / 140.f, 10.f);
                CohTrackScrollR = FMath::Fmod(CohTrackScrollR + (RightSpd * Dt) / 140.f, 10.f);
                if (CohTrackMIDL) CohTrackMIDL->SetScalarParameterValue(TEXT("TrackScrollU"), CohTrackScrollL);
                if (CohTrackMIDR) CohTrackMIDR->SetScalarParameterValue(TEXT("TrackScrollU"), CohTrackScrollR);
            }

            const float WheelDeltaDeg = FMath::RadiansToDegrees((FwdSpd * Dt) / FMath::Max(15.f, CohWheelRadiusCm));
            CohWheelSpinDeg = FMath::Fmod(CohWheelSpinDeg + WheelDeltaDeg, 360.f);
            const float SteerSign = (FwdSpd < -15.f) ? -1.f : 1.f;
            const float SteerDeg = bCohTrackedVehicle ? 0.f : FMath::Clamp(YawRateDeg * 0.42f * SteerSign, -28.f, 28.f);
            for (int32 wi = 0; wi < WheelComps.Num(); ++wi)
            {
                if (UStaticMeshComponent* WC = WheelComps[wi])
                {
                    const float WSteer = CohSteerWheelIndices.Contains(wi) ? SteerDeg : 0.f;
                    const float BaseY = CohWheelBaseYawDeg.IsValidIndex(wi) ? CohWheelBaseYawDeg[wi] : 0.f;
                    WC->SetRelativeRotation(FRotator(-CohWheelSpinDeg, BaseY + WSteer, 0.f));
                }
            }

            const float TargetScorch = FMath::Clamp((1.f - GetHealthRatio()) * 1.15f - 0.15f, 0.f, 0.85f);
            if (FMath::Abs(TargetScorch - CohLastDamageScorch) > 0.02f)
            {
                UpdateCohVehicleScorch(TargetScorch);
            }
        }

        // Persistent speed-driven vehicle dust trail handle via UWW3VfxDirector (detached on death / EndPlay)
        const float Vel2D = static_cast<float>(CurrentVel2D.Size());
        UWW3VfxDirector* VfxDir = W ? W->GetSubsystem<UWW3VfxDirector>() : nullptr;
        if (VfxDir)
        {
            if (bIsCurrentlyMoving && Vel2D > 45.f)
            {
                if (DustTrailVfxHandle <= 0)
                {
                    const float TrailScale = FMath::Clamp(VisualRadius / 185.f, 0.65f, 1.45f);
                    USceneComponent* AttachTarget = ModelPivot ? static_cast<USceneComponent*>(ModelPivot.Get()) : GetRootComponent();
                    DustTrailVfxHandle = VfxDir->AttachDustTrail(AttachTarget, Vel2D, TrailScale);
                }
                else
                {
                    VfxDir->UpdateDustTrailSpeed(DustTrailVfxHandle, Vel2D);
                }
            }
            else if (DustTrailVfxHandle > 0)
            {
                VfxDir->UpdateDustTrailSpeed(DustTrailVfxHandle, 0.f);
            }
            DustEmitAccum = 0.f;
        }
        else
        {
            // Fallback if director unavailable
            UWW3VFXSubsystem* VfxSys = W ? W->GetSubsystem<UWW3VFXSubsystem>() : nullptr;
            const bool bUseNiagara = (VfxSys && VfxSys->GetLoadedSystemCount() > 0);
            if (!bUseNiagara && bIsCurrentlyMoving && Vel2D > 45.f && GM)
            {
                ExhaustTimer -= Dt;
                if (ExhaustTimer <= 0.f)
                {
                    ExhaustTimer = FMath::FRandRange(1.05f, 1.65f);
                    const FVector Fwd = GetActorForwardVector().GetSafeNormal2D();
                    const FVector Right = GetActorRightVector().GetSafeNormal2D();
                    const FVector ExhaustPos = GetActorLocation() - Fwd * (VisualRadius * 0.74f) + Right * (VisualRadius * 0.24f) + FVector(0.f, 0.f, VisualHeight * 0.42f);
                    GM->SpawnSmokePuff(ExhaustPos, VisualRadius * 0.18f, 0.60f);
                }
            }

            if (bIsCurrentlyMoving && Vel2D > 140.f && GM && W)
            {
                DustEmitAccum += Dt;
                if (DustEmitAccum >= 0.24f)
                {
                    DustEmitAccum -= 0.24f;
                    DustTrackSide = -DustTrackSide;
                    const FVector Fwd = GetActorForwardVector().GetSafeNormal2D();
                    const FVector Right = GetActorRightVector().GetSafeNormal2D();
                    const FVector RearDustPos = GetActorLocation()
                        - Fwd * (VisualRadius * 0.86f)
                        + Right * (static_cast<float>(DustTrackSide) * VisualRadius * 0.38f)
                        + FVector(0.f, 0.f, 12.f);
                    const float SpeedNorm = FMath::Clamp(Vel2D / 420.f, 0.65f, 1.35f);
                    const float SizeNorm  = FMath::Clamp(VisualRadius / 185.f, 0.65f, 1.45f);
                    AWW3FXActor::SpawnDustPuff(W, RearDustPos, GM->GetBiomeDustTint(), SpeedNorm * SizeNorm, 0.82f);
                }
            }
            else
            {
                DustEmitAccum = 0.f;
            }
        }

        UpdateEngineAudioLoop();
    }
    else if (Def.Category == EWW3Category::Aircraft && ModelPivot)
    {
        // Rotor RPM spool-up (0.15 -> 1.0 over 1.8s on spawn/liftoff!) + spinning main & tail rotors + cyclic pitch/bank
        if (IsHeliAircraft())
        {
            HeliRotorRPM = FMath::FInterpConstantTo(HeliRotorRPM, 1.0f, Dt, (1.0f - 0.15f) / 1.8f);
        }
        const float RotorMul = IsHeliAircraft() ? HeliRotorRPM : 1.0f;
        if (RotorPivot)
        {
            RotorPivot->AddLocalRotation(FRotator(0.f, 1680.f * RotorMul * Dt, 0.f));
        }
        if (TandemRearRotorPivot)
        {
            TandemRearRotorPivot->AddLocalRotation(FRotator(0.f, -1680.f * RotorMul * Dt, 0.f));
        }
        if (TailRotorPivot)
        {
            TailRotorPivot->AddLocalRotation(FRotator(2400.f * RotorMul * Dt, 0.f, 0.f));
        }
        ModelPivot->SetRelativeRotation(FRotator(AircraftPitchDeg, 0.f, BankAngle));
        if (IsHeliAircraft())
        {
            UpdateEngineAudioLoop();
        }

        // Drone glowing EO/IR orb & MuzzleLight intentionally disabled on all drones (Reaper already has modeled dark EO/IR gimbal)

        // Low-pass / hover helicopter rotor wash ground-dust ring directly beneath rotor disc
        if (IsHeliAircraft() && !bIsAirliftTransport && GM && W)
        {
            const float HeliSpeed2D = static_cast<float>(CurrentVel2D.Size());
            const bool bSlowOrFlaring = (HeliSpeed2D < 290.f) || (AircraftPitchDeg > 5.5f);
            if (bSlowOrFlaring)
            {
                RotorWashTimer -= Dt;
                if (RotorWashTimer <= 0.f)
                {
                    RotorWashTimer = FMath::FRandRange(0.55f, 0.85f);
                    const FVector HLoc = GetActorLocation();
                    float WashGroundZ = 0.f;
                    if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
                    {
                        WashGroundZ = PathSys->SampleTerrainHeightZ(HLoc, true);
                    }
                    if (WashGroundZ < -25.f) WashGroundZ = -60.f; // Sea spray on water surface
                    RotorWashAngle += 1.05f;
                    const float RingR = VisualRadius * FMath::FRandRange(0.46f, 0.78f);
                    const FVector OffA(FMath::Cos(RotorWashAngle) * RingR, FMath::Sin(RotorWashAngle) * RingR, 0.f);
                    const FVector BaseG(HLoc.X, HLoc.Y, WashGroundZ + 14.f);
                    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
                    {
                        VfxDir->SpawnDustPuff(BaseG + OffA, VisualRadius * 0.34f, 0.85f, GM->GetBiomeDustTint());
                    }
                    else if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>(); VfxSys && VfxSys->GetLoadedSystemCount() > 0)
                    {
                        VfxSys->SpawnVehicleDust(BaseG + OffA, 0.42f);
                    }
                    else
                    {
                        GM->SpawnDustPuff(BaseG + OffA, VisualRadius * 0.28f, 0.75f);
                    }
                }
            }
        }
    }
    else if (Def.Category == EWW3Category::Naval && ModelPivot)
    {
        // Authentic slow sea-swell buoyancy pitch & roll + Cycle 5 crisp white-cyan bow & stern seafoam wakes (zero GC!)
        const float TimeSec = W ? W->TimeSeconds : 0.f;
        const float NavalPhase = static_cast<float>(GetUniqueID()) * 1.37f;
        const float SwellPitch = FMath::Sin(TimeSec * 0.92f + NavalPhase) * 1.6f;
        const float SwellRoll  = FMath::Cos(TimeSec * 1.18f + NavalPhase * 0.7f) * 2.2f;
        ModelPivot->SetRelativeRotation(FRotator(SwellPitch, 0.f, SwellRoll));

        const float NavalSpeed2D = static_cast<float>(CurrentVel2D.Size());
        if (bIsCurrentlyMoving && NavalSpeed2D > 55.f && GM && W)
        {
            DustEmitAccum += Dt;
            if (DustEmitAccum >= 0.22f)
            {
                DustEmitAccum = FMath::Min(DustEmitAccum - 0.22f, 0.22f);
                DustTrackSide = -DustTrackSide;
                const FVector Fwd = GetActorForwardVector().GetSafeNormal2D();
                const FVector Right = GetActorRightVector().GetSafeNormal2D();
                const FVector ShipLoc = GetActorLocation();
                const float SideSign = static_cast<float>(DustTrackSide);
                const float SpeedNorm = FMath::Clamp(NavalSpeed2D / 260.f, 0.75f, 1.65f);
                const float HullNorm  = FMath::Clamp(VisualRadius / 520.f, 0.75f, 1.95f);
                const float WakeScale = SpeedNorm * HullNorm;
                const FLinearColor SeafoamTint(0.84f, 0.94f, 0.98f, 1.f);

                const FVector SternPos = ShipLoc
                    - Fwd * (VisualRadius * 0.88f)
                    + Right * (SideSign * VisualRadius * 0.14f)
                    + FVector(0.f, 0.f, 6.f);
                AWW3FXActor::SpawnDustPuff(W, SternPos, SeafoamTint, WakeScale, 1.6f);

                const FVector BowPos = ShipLoc
                    + Fwd * (VisualRadius * 0.68f)
                    + Right * (SideSign * VisualRadius * 0.26f)
                    + FVector(0.f, 0.f, 5.f);
                AWW3FXActor::SpawnDustPuff(W, BowPos, SeafoamTint, WakeScale * 0.72f, 1.25f);
            }
        }
        else
        {
            DustEmitAccum = 0.f;
        }
    }
    else if (IsBuilding() && FlagBannerMesh)
    {
        // Subtle live wind flutter on waving 3D cloth flagpole banners
        AnimPhase += Dt * 4.2f;
        const float FlagPhase = AnimPhase + static_cast<float>(GetUniqueID()) * 0.73f;
        const float BaseRoll = bIsUsingWave7FlagMesh ? 0.f : 90.f;
        FlagBannerMesh->SetRelativeRotation(FRotator(FMath::Sin(FlagPhase * 0.7f) * 2.5f, FMath::Sin(FlagPhase) * 14.f, BaseRoll + FMath::Cos(FlagPhase * 1.45f) * 3.5f));
    }

    // Damaged vehicles (<50% HP) & Cycle 6 damaged buildings (<55% HP) emit CoH3 dark battle smoke & subtle rising orange embers (zero-GC, capped, skipped headless!)
    const float DamageSmokeThreshold = IsBuilding() ? 0.55f : 0.50f;
    if (!bDead && FApp::CanEverRender() && GM && (IsBuilding() || Def.Category == EWW3Category::Vehicle) && GetHealthRatio() < DamageSmokeThreshold)
    {
        SmokeTimer -= Dt;
        if (SmokeTimer <= 0.f)
        {
            SmokeTimer = IsBuilding() ? FMath::FRandRange(0.85f, 1.00f) : FMath::FRandRange(0.55f, 1.05f);
            if (GM->ActiveFXCount < 82)
            {
                const float SpreadXY = IsBuilding() ? FMath::Clamp(VisualRadius * 0.28f, 75.f, 220.f) : 75.f;
                const FVector SmokePos = GetActorLocation() + FVector(
                    FMath::FRandRange(-SpreadXY, SpreadXY),
                    FMath::FRandRange(-SpreadXY, SpreadXY),
                    VisualHeight * (IsBuilding() ? 0.56f : 0.48f));
                UWW3VfxDirector* BldgVfxDir = W ? W->GetSubsystem<UWW3VfxDirector>() : nullptr;
                if (BldgVfxDir)
                {
                    BldgVfxDir->SpawnSmokePuff(SmokePos, VisualRadius * (IsBuilding() ? 0.46f : 0.60f), IsBuilding() ? 2.4f : 1.9f, FLinearColor(0.28f, 0.26f, 0.24f, 0.82f));
                }
                else if (UWW3VFXSubsystem* VfxSys = W ? W->GetSubsystem<UWW3VFXSubsystem>() : nullptr; VfxSys && VfxSys->GetLoadedSystemCount() > 0)
                {
                    VfxSys->SpawnWreckFireSmoke(SmokePos, FMath::Clamp(VisualRadius / 520.f, 0.55f, 1.35f));
                }
                else
                {
                    GM->SpawnSmokePuff(SmokePos, VisualRadius * (IsBuilding() ? 0.46f : 0.60f), IsBuilding() ? 1.95f : 1.65f);
                }
                if (IsBuilding() && W && GM->ActiveFXCount < 68 && !(GM->bIsAuthoredMap && BldgVfxDir))
                {
                    // Subtle rising orange-amber ember puff from burning damaged structures
                    const FVector EmberPos = SmokePos + FVector(FMath::FRandRange(-40.f, 40.f), FMath::FRandRange(-40.f, 40.f), 24.f);
                    AWW3FXActor::SpawnDustPuff(W, EmberPos, FLinearColor(0.98f, 0.42f, 0.10f, 0.46f), FMath::Clamp(VisualRadius / 520.f, 0.50f, 1.05f), 0.92f);
                }
            }
        }
    }
}

float AWW3Entity::RangeUU() const
{
    const float K = GM ? GM->UUPerSimPx : 10.f;
    float ModRng = 1.f;
    if (const FWW3TeamState* TS = GM ? GM->GetTeamConst(Team) : nullptr)
    {
        ModRng *= FMath::Max(0.25f, TS->ActiveMods.WeaponRangeMult);
        const bool bIsArty = (Def.Cls == TEXT("arty") || Def.Weapon.Type == TEXT("arty") || Def.Weapon.Type == TEXT("rocket"));
        if (bIsArty)
        {
            ModRng *= FMath::Max(0.25f, TS->ActiveMods.ArtilleryRangeMult);
        }
        const bool bIsAirArtyDrone = (Def.Category == EWW3Category::Aircraft || bIsArty || Def.Cls == TEXT("drone") || IsDroneAircraft());
        if (bIsAirArtyDrone)
        {
            ModRng *= FMath::Max(0.25f, TS->ActiveMods.AirArtyDroneRangeMult);
        }
    }
    const float GarrisonMult = bInGarrison ? WW3CombatConst::GarrisonRangeBonusMult : 1.f;
    const float RawRangeUU = Def.Weapon.Range * K * ModRng * GarrisonMult;
    if (IsSuicideDrone())
    {
        return FMath::Clamp(RawRangeUU, 95.f, 115.f);
    }
    return FMath::Max(420.f, RawRangeUU);
}

float AWW3Entity::SightRadiusUU() const
{
    if (IsBuilding())
    {
        if (Def.Key == TEXT("radar") || Def.Key == TEXT("radio"))
        {
            return (bPoweredOffline || EWDisabledTimer > 0.f) ? 1800.f : 6500.f;
        }
        return 3800.f;
    }
    if (Def.Category == EWW3Category::Aircraft) return 5600.f;
    return FMath::Max(2800.f, RangeUU() * 1.40f);
}

bool AWW3Entity::IsSuppressed() const { return Suppression >= WW3CombatConst::SuppressedThreshold; }
bool AWW3Entity::IsPinned() const { return Suppression >= WW3CombatConst::PinnedThreshold; }
EWW3SuppressionState AWW3Entity::GetSuppressionState() const { return FWW3CombatMechanics::ClassifySuppression(Suppression); }

void AWW3Entity::SetSelected(bool bNew)
{
    const bool bWasSelected = bSelected;
    bSelected = bNew;
    if (SelectRing)
    {
        SelectRing->SetVisibility(bNew);
    }
    if (bNew && !bWasSelected && Team == 0 && !bDead && GM && !GM->bInMainMenu)
    {
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayBarkByName(FactionKey, Def.bLeader ? TEXT("hsel") : TEXT("select"),
                GetActorLocation(), static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.90f);
        }
    }
}

void AWW3Entity::AwardKill(float VictimCost)
{
    ++KillCount;
    const float UnitCost = static_cast<float>(Def.CostFunds);
    const float XPGain = (VictimCost > 0.f) ? VictimCost : FMath::Max(WW3CombatRules::VetBaseMinCost, UnitCost);
    UnitXP += XPGain;

    bool bPromoted = false;
    while (VetRank < 3)
    {
        const float NeedXP = WW3CombatRules::GetVetXPThreshold(VetRank + 1, UnitCost);
        if (UnitXP < NeedXP)
        {
            break;
        }
        ++VetRank;
        bPromoted = true;
    }

    if (bPromoted)
    {
        // P4 Veterancy parity: full heal on rank-up!
        Health = MaxHealth;
        if (GM)
        {
            GM->SpawnImpactFX(GetActorLocation() + FVector(0.f, 0.f, VisualHeight * 0.7f), 110.f, FLinearColor(1.f, 0.85f, 0.22f), 0.65f);
            const TCHAR* RankTag = (VetRank >= 3) ? TEXT("HEROIC (RANK 3)") : ((VetRank == 2) ? TEXT("ELITE (RANK 2)") : TEXT("VETERAN (RANK 1)"));
            GM->PushFloatingCombatText(RankTag, GetActorLocation() + FVector(0.f, 0.f, VisualHeight + 76.f), FLinearColor(1.f, 0.86f, 0.24f, 1.f), 2.0f);
        }
    }
}

void AWW3Entity::ExecuteMoveInternal(const FVector& Dest, bool bInAttackMove, bool bClearQueue)
{
    if (IsBuilding()) { RallyPoint = Dest; bHasRally = true; return; }
    if (bClearQueue) ClearWaypointQueue();
    bPlayerRetreating = false;
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    PendingGarrisonTarget.Reset();
    bHasCoverSnapSlots = false;
    bHasPendingCoverSprint = false;
    if (bInGarrison) ExitGarrison();
    if (bInDugout) { bInDugout = false; CurrentCover = EWW3CoverLevel::None; SyncCoverStateEnum(); }
    MoveTarget = FVector(Dest.X, Dest.Y, BaseZ);
    if (IsDroneAircraft() || IsJetAircraft())
    {
        DroneOrbitCenter = FVector2D(Dest.X, Dest.Y);
        bHasDroneOrbitCenter = true;
    }
    bHasMove = true;
    bAttackMove = bInAttackMove;
    bExplicitAttackOrder = false;
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bEngagingMassTarget = false;
    AttackTarget = nullptr;
    bKamikazeDiving = false;
    bKamikazeDiveSoundPlayed = false;
    if (bInAttackMove)
    {
        ScanTimer = FMath::Min(ScanTimer, 0.08f);
    }
    BuildSite = nullptr;
    RepairBuildingTarget.Reset();
    bHasLastPursuitTargetPos = false;
    ResetPathProgressTracking();
    RequestPathTo(MoveTarget, Def.Cls == TEXT("harv") || Def.Cls == TEXT("dozer"));
}

void AWW3Entity::OrderMove(const FVector& Dest, bool bInAttackMove)
{
    ExecuteMoveInternal(Dest, bInAttackMove, true);
    if (!IsBuilding() && Team == 0 && GM && !GM->bInMainMenu)
    {
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayBarkByName(FactionKey, Def.bLeader ? TEXT("hmove") : TEXT("move"),
                Dest, static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.90f);
        }
    }
}

void AWW3Entity::ClearWaypointQueue()
{
    WaypointQueue.Reset();
}

void AWW3Entity::QueueWaypointOrder(EWW3MassOrderType OrderType, const FVector& TargetLoc, AWW3Entity* TargetEntity)
{
    if (!IsAlive()) return;
    if (IsBuilding())
    {
        RallyPoint = TargetLoc;
        bHasRally = true;
        return;
    }

    // If completely idle with no queued waypoints, execute the first order immediately
    if (IsIdle() && WaypointQueue.IsEmpty())
    {
        if (OrderType == EWW3MassOrderType::AttackMove)
        {
            ExecuteMoveInternal(TargetLoc, true, false);
        }
        else if (OrderType == EWW3MassOrderType::ForceFireGround)
        {
            OrderForceFireGround(TargetLoc);
        }
        else if (OrderType == EWW3MassOrderType::Guard)
        {
            OrderGuard(TargetLoc);
        }
        else if (OrderType == EWW3MassOrderType::AttackTarget && TargetEntity && TargetEntity->IsAlive())
        {
            OrderAttack(TargetEntity);
        }
        else
        {
            ExecuteMoveInternal(TargetLoc, false, false);
        }
        return;
    }

    if (WaypointQueue.Num() >= MaxQueuedWaypoints) return;

    FWW3UnifiedWaypoint WP;
    WP.OrderType = OrderType;
    WP.WorldPos = FVector(TargetLoc.X, TargetLoc.Y, BaseZ);
    WP.TargetDeterministicId = (TargetEntity && TargetEntity->IsAlive()) ? TargetEntity->UniqueEntityId : 0u;
    WaypointQueue.Add(WP);
}

bool AWW3Entity::AdvanceWaypointQueue()
{
    while (WaypointQueue.Num() > 0)
    {
        const FWW3UnifiedWaypoint NextWP = WaypointQueue[0];
        WaypointQueue.RemoveAt(0);

        if (NextWP.OrderType == EWW3MassOrderType::AttackMove)
        {
            ExecuteMoveInternal(NextWP.WorldPos, true, false);
            return true;
        }
        if (NextWP.OrderType == EWW3MassOrderType::ForceFireGround)
        {
            bForceFireGround = true;
            bForceFireEntity = false;
            ForceFireTarget.Reset();
            ForceFireLocation = NextWP.WorldPos;
            AttackTarget = nullptr;
            bExplicitAttackOrder = false;
            bGuardOrder = false;
            GuardFollowTarget.Reset();
            bEngagingMassTarget = false;
            BuildSite = nullptr;
            RepairBuildingTarget.Reset();
            if (static_cast<float>(FVector::Dist2D(GetActorLocation(), ForceFireLocation)) > RangeUU() * 0.90f)
            {
                MoveTarget = FVector(ForceFireLocation.X, ForceFireLocation.Y, BaseZ);
                bHasMove = true;
                bAttackMove = false;
                ResetPathProgressTracking();
                RequestPathTo(MoveTarget, false);
            }
            return true;
        }
        if (NextWP.OrderType == EWW3MassOrderType::Guard)
        {
            bForceFireGround = false;
            bForceFireEntity = false;
            ForceFireTarget.Reset();
            bGuardOrder = true;
            GuardFollowTarget.Reset();
            bExplicitAttackOrder = false;
            AttackTarget = nullptr;
            bEngagingMassTarget = false;
            GuardAnchor = FVector(NextWP.WorldPos.X, NextWP.WorldPos.Y, BaseZ);
            MoveTarget = GuardAnchor;
            if (IsDroneAircraft() || IsJetAircraft())
            {
                DroneOrbitCenter = FVector2D(NextWP.WorldPos.X, NextWP.WorldPos.Y);
                bHasDroneOrbitCenter = true;
            }
            bHasMove = true;
            bAttackMove = true;
            ScanTimer = FMath::Min(ScanTimer, 0.08f);
            BuildSite = nullptr;
            RepairBuildingTarget.Reset();
            ResetPathProgressTracking();
            RequestPathTo(MoveTarget, false);
            return true;
        }
        if (NextWP.OrderType == EWW3MassOrderType::AttackTarget && NextWP.TargetDeterministicId != 0 && GM)
        {
            if (AWW3Entity* TargetEnt = GM->FindEntityByUniqueId(NextWP.TargetDeterministicId); TargetEnt && TargetEnt->IsAlive())
            {
                bForceFireGround = false;
                bForceFireEntity = false;
                ForceFireTarget.Reset();
                AttackTarget = TargetEnt;
                bHasMove = false;
                bExplicitAttackOrder = true;
                bGuardOrder = false;
                GuardFollowTarget.Reset();
                bEngagingMassTarget = false;
                BuildSite = nullptr;
                RepairBuildingTarget.Reset();
                bHasLastPursuitTargetPos = false;
                ResetPathProgressTracking();
                RequestPathTo(TargetEnt->GetActorLocation(), false);
                return true;
            }
            ExecuteMoveInternal(NextWP.WorldPos, true, false);
            return true;
        }

        ExecuteMoveInternal(NextWP.WorldPos, false, false);
        return true;
    }
    return false;
}

void AWW3Entity::OrderForceFireGround(const FVector& TargetLoc)
{
    if (!IsAlive() || Def.bNoAttack || Def.Weapon.Damage <= 0.f) return;
    ClearWaypointQueue();
    bPlayerRetreating = false;
    AttackTarget = nullptr;
    bExplicitAttackOrder = false;
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    bEngagingMassTarget = false;
    BuildSite = nullptr;
    RepairBuildingTarget.Reset();

    float GroundZ = static_cast<float>(TargetLoc.Z);
    if (UWorld* W = GetWorld())
    {
        if (const UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>())
        {
            if (PathSys->IsGridBuilt())
            {
                GroundZ = PathSys->SampleTerrainHeightZ(TargetLoc, true);
            }
        }
    }

    bForceFireGround = true;
    ForceFireLocation = FVector(TargetLoc.X, TargetLoc.Y, GroundZ);

    if (!IsBuilding())
    {
        const float Dist = static_cast<float>(FVector::Dist2D(GetActorLocation(), ForceFireLocation));
        if (Dist > RangeUU() * 0.90f)
        {
            if (bInDugout) { bInDugout = false; CurrentCover = EWW3CoverLevel::None; SyncCoverStateEnum(); }
            MoveTarget = FVector(ForceFireLocation.X, ForceFireLocation.Y, BaseZ);
            bHasMove = true;
            bAttackMove = false;
            ResetPathProgressTracking();
            RequestPathTo(MoveTarget, false);
        }
        else
        {
            bHasMove = false;
            PathWaypoints.Reset();
            PathWaypointIdx = 0;
        }
    }
}

void AWW3Entity::OrderForceFireEntity(AWW3Entity* Target)
{
    if (!IsAlive() || Def.bNoAttack || Def.Weapon.Damage <= 0.f) return;
    if (!Target || !Target->IsAlive() || Target == this) return;
    ClearWaypointQueue();
    bPlayerRetreating = false;
    AttackTarget = nullptr;
    bExplicitAttackOrder = false;
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bForceFireGround = false;
    bEngagingMassTarget = false;
    BuildSite = nullptr;
    RepairBuildingTarget.Reset();
    PendingGarrisonTarget.Reset();
    bHasCoverSnapSlots = false;

    bForceFireEntity = true;
    ForceFireTarget = Target;

    if (!IsBuilding())
    {
        const float Dist = static_cast<float>(FVector::Dist2D(GetActorLocation(), Target->GetActorLocation())) - Target->GetSelectRadius();
        if (IsSuicideDrone() || IsJetAircraft() || Dist > RangeUU() * 0.90f)
        {
            if (bInDugout) { bInDugout = false; CurrentCover = EWW3CoverLevel::None; SyncCoverStateEnum(); }
            MoveTarget = FVector(Target->GetActorLocation().X, Target->GetActorLocation().Y, BaseZ);
            bHasMove = true;
            bAttackMove = false;
            bHasLastPursuitTargetPos = false;
            ResetPathProgressTracking();
            if (!bInGarrison)
            {
                RequestPathTo(MoveTarget, false);
            }
        }
        else
        {
            bHasMove = false;
            PathWaypoints.Reset();
            PathWaypointIdx = 0;
        }
    }
    if (Team == 0 && GM && !GM->bInMainMenu)
    {
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayBarkByName(FactionKey, Def.bLeader ? TEXT("hatk") : TEXT("attack"),
                Target->GetActorLocation(), static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.90f);
        }
    }
}

void AWW3Entity::OrderAttack(AWW3Entity* Target)
{
    if (IsBuilding() || !IsCombatUnit() || !Target) return;
    ClearWaypointQueue();
    bPlayerRetreating = false;
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    PendingGarrisonTarget.Reset();
    bHasCoverSnapSlots = false;
    AttackTarget = Target;
    bHasMove = false;
    bExplicitAttackOrder = true;
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bEngagingMassTarget = false;
    BuildSite = nullptr;
    RepairBuildingTarget.Reset();
    bHasLastPursuitTargetPos = false;
    ResetPathProgressTracking();
    if (!bInGarrison)
    {
        RequestPathTo(Target->GetActorLocation(), false);
    }
    if (Team == 0 && GM && !GM->bInMainMenu)
    {
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayBarkByName(FactionKey, Def.bLeader ? TEXT("hatk") : TEXT("attack"),
                Target->GetActorLocation(), static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.90f);
        }
    }
}

void AWW3Entity::OrderGuard(const FVector& Anchor)
{
    if (IsBuilding()) return;
    ClearWaypointQueue();
    bPlayerRetreating = false;
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    PendingGarrisonTarget.Reset();
    bHasCoverSnapSlots = false;
    bHasPendingCoverSprint = false;
    if (bInGarrison) ExitGarrison();
    if (bInDugout) { bInDugout = false; CurrentCover = EWW3CoverLevel::None; SyncCoverStateEnum(); }
    bGuardOrder = true;
    GuardFollowTarget.Reset();
    bExplicitAttackOrder = false;
    AttackTarget = nullptr;
    bEngagingMassTarget = false;
    GuardAnchor = FVector(Anchor.X, Anchor.Y, BaseZ);
    MoveTarget = GuardAnchor;
    if (IsDroneAircraft() || IsJetAircraft())
    {
        DroneOrbitCenter = FVector2D(Anchor.X, Anchor.Y);
        bHasDroneOrbitCenter = true;
    }
    bHasMove = true;
    bAttackMove = true;
    ScanTimer = FMath::Min(ScanTimer, 0.08f);
    BuildSite = nullptr;
    RepairBuildingTarget.Reset();
    bHasLastPursuitTargetPos = false;
    ResetPathProgressTracking();
    RequestPathTo(MoveTarget, false);
    if (Team == 0 && GM && !GM->bInMainMenu)
    {
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayBarkByName(FactionKey, Def.bLeader ? TEXT("hmove") : TEXT("move"),
                GuardAnchor, static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.90f);
        }
    }
}

void AWW3Entity::OrderGuardEntity(AWW3Entity* FriendlyTarget)
{
    if (IsBuilding()) return;
    if (!FriendlyTarget || !FriendlyTarget->IsAlive() || FriendlyTarget == this)
    {
        OrderGuard(GetActorLocation());
        return;
    }
    ClearWaypointQueue();
    bPlayerRetreating = false;
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    PendingGarrisonTarget.Reset();
    bHasCoverSnapSlots = false;
    bHasPendingCoverSprint = false;
    if (bInGarrison) ExitGarrison();
    if (bInDugout) { bInDugout = false; CurrentCover = EWW3CoverLevel::None; SyncCoverStateEnum(); }
    bGuardOrder = true;
    GuardFollowTarget = FriendlyTarget;
    bExplicitAttackOrder = false;
    AttackTarget = nullptr;
    bEngagingMassTarget = false;
    const FVector AnchorLoc = FriendlyTarget->GetActorLocation();
    GuardAnchor = FVector(AnchorLoc.X, AnchorLoc.Y, BaseZ);
    const uint32 SeedId = (UniqueEntityId != 0u) ? UniqueEntityId : GetUniqueID();
    const float EscortAngle = static_cast<float>(SeedId % 12u) * 0.523599f;
    const float EscortDist = FriendlyTarget->GetSelectRadius() + VisualRadius + 240.f;
    MoveTarget = FVector(
        AnchorLoc.X + FMath::Cos(EscortAngle) * EscortDist,
        AnchorLoc.Y + FMath::Sin(EscortAngle) * EscortDist,
        BaseZ);
    if (IsDroneAircraft() || IsJetAircraft())
    {
        DroneOrbitCenter = FVector2D(AnchorLoc.X, AnchorLoc.Y);
        bHasDroneOrbitCenter = true;
    }
    bHasMove = true;
    bAttackMove = true;
    ScanTimer = FMath::Min(ScanTimer, 0.08f);
    BuildSite = nullptr;
    RepairBuildingTarget.Reset();
    bHasLastPursuitTargetPos = false;
    ResetPathProgressTracking();
    RequestPathTo(MoveTarget, false);
    if (Team == 0 && GM && !GM->bInMainMenu)
    {
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayBarkByName(FactionKey, Def.bLeader ? TEXT("hmove") : TEXT("move"),
                GuardAnchor, static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.90f);
        }
    }
}

void AWW3Entity::OrderScatter(const FVector& AwayFromOrigin, int32 ScatterIdx, int32 ScatterTotal)
{
    if (IsBuilding() || !IsAlive()) return;
    const FVector MyLoc = GetActorLocation();
    FVector Dir = (MyLoc - AwayFromOrigin).GetSafeNormal2D();
    const uint32 SeedId = (UniqueEntityId != 0u) ? UniqueEntityId : GetUniqueID();
    if (Dir.IsNearlyZero() || FVector::DistSquared2D(MyLoc, AwayFromOrigin) < FMath::Square(35.f))
    {
        const float Angle = static_cast<float>(ScatterIdx) * 2.399963f + static_cast<float>(SeedId % 17u) * 0.3696f;
        Dir = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
    }
    else if (ScatterTotal > 1)
    {
        const float FanDeg = (static_cast<float>((ScatterIdx + static_cast<int32>(SeedId % 5u)) % 5) - 2.f) * 9.f;
        Dir = Dir.RotateAngleAxis(FanDeg, FVector::UpVector).GetSafeNormal2D();
    }
    const float Frac = static_cast<float>((SeedId + static_cast<uint32>(ScatterIdx * 7)) % 11u) / 10.f;
    const float ScatterDist = FMath::Lerp(520.f, 740.f, Frac);
    FVector Dest = MyLoc + Dir * ScatterDist;
    Dest.X = FMath::Clamp(static_cast<float>(Dest.X), -21200.f, 21200.f);
    Dest.Y = FMath::Clamp(static_cast<float>(Dest.Y), -14800.f, 14800.f);
    Dest.Z = BaseZ;
    ExecuteMoveInternal(Dest, false, true);
}

void AWW3Entity::NotifyIncomingStrikeDanger(const FVector& StrikeWorldPos, float DangerRadiusUU)
{
    if (IsBuilding() || !IsAlive() || bInGarrison || IsRouting() || Def.Category == EWW3Category::Aircraft) return;
    const float NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
    // Record short-lived danger zone so nearby units also self-evade in TickMoraleAndSupply
    GIncomingDangerZones.RemoveAll([NowSec](const FWW3IncomingDangerZone& Z)
    {
        return (NowSec > Z.ExpireWorldTime) || (Z.ExpireWorldTime - NowSec > 12.f);
    });
    if (GIncomingDangerZones.Num() < 24)
    {
        GIncomingDangerZones.Add({ StrikeWorldPos, DangerRadiusUU, NowSec + 4.5f });
    }
    if (bForceFireGround || bForceFireEntity || bPlayerRetreating) return;
    const float TriggerR = DangerRadiusUU + VisualRadius;
    if (FVector::DistSquared2D(GetActorLocation(), StrikeWorldPos) <= FMath::Square(TriggerR))
    {
        const uint32 SeedIdx = static_cast<uint32>((UniqueEntityId != 0u ? UniqueEntityId : GetUniqueID()) % 5u);
        OrderScatter(StrikeWorldPos, static_cast<int32>(SeedIdx), 5);
    }
}

void AWW3Entity::OrderStop()
{
    ClearWaypointQueue();
    bPlayerRetreating = false;
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    bHasMove = false;
    bExplicitAttackOrder = false;
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bEngagingMassTarget = false;
    bKamikazeDiving = false;
    bKamikazeDiveSoundPlayed = false;
    AttackTarget = nullptr;
    BuildSite = nullptr;
    RepairBuildingTarget.Reset();
    MoveOrderGroupId = 0;
    bReverseGearActive = false;
    bHasLastPursuitTargetPos = false;
    bHasPendingCoverSprint = false;
    WheeledKTurnTimer = 0.f;
    ResetPathProgressTracking();
    EngineThrottle = 0.f;
    if (Def.Category == EWW3Category::Vehicle)
    {
        // Physical braking nose-dive impulse + braking dust puff; do NOT zero CurrentVel2D so armor decelerates smoothly through MaxBrakeUU!
        const FVector2D Fwd2D(static_cast<float>(GetActorForwardVector().X), static_cast<float>(GetActorForwardVector().Y));
        const float CurFwdSpd = static_cast<float>(FVector2D::DotProduct(CurrentVel2D, Fwd2D.GetSafeNormal()));
        if (FMath::Abs(CurFwdSpd) > 35.f)
        {
            Suspension.PitchVel -= FMath::Clamp(CurFwdSpd * 0.14f, -45.f, 56.f);
            if (FMath::Abs(CurFwdSpd) > 65.f)
            {
                if (UWorld* BrakeW = GetWorld())
                {
                    if (UWW3VfxDirector* VfxDir = BrakeW->GetSubsystem<UWW3VfxDirector>())
                    {
                        const FVector Fwd3 = GetActorForwardVector().GetSafeNormal2D();
                        const FVector DustPos = GetActorLocation() + Fwd3 * (VisualRadius * 0.45f) + FVector(0.f, 0.f, 12.f);
                        const FLinearColor DustTint = GM ? GM->GetBiomeDustTint() : FLinearColor(0.86f, 0.78f, 0.62f, 1.f);
                        VfxDir->SpawnDustPuff(DustPos, FMath::Clamp(VisualRadius * 0.55f, 95.f, 185.f), 0.95f, DustTint);
                    }
                }
            }
        }
    }
    // Infantry decelerate smoothly with momentum instead of snapping to zero in 1 frame
    if (!IsHeliAircraft() && Def.Category != EWW3Category::Vehicle && Def.Category != EWW3Category::Infantry)
    {
        CurrentVel2D = FVector2D::ZeroVector;
    }
    PathWaypoints.Reset();
    PathWaypointIdx = 0;
}

void AWW3Entity::SetStance(EWW3TacticalStance NewStance)
{
    if (IsBuilding()) return;
    Stance = NewStance;
    if (NewStance == EWW3TacticalStance::Ambush)
    {
        bAmbushFirstShotReady = true;
    }
    else if (NewStance == EWW3TacticalStance::PullBack)
    {
        OrderRetreat();
    }
}

bool AWW3Entity::TryPopSmoke()
{
    if (IsBuilding() || !IsAlive() || SmokeCharges <= 0 || SmokeCooldown > 0.f || !GM) return false;
    --SmokeCharges;
    SmokeCooldown = WW3CombatRules::SmokeCooldownSec;
    const float Radius = (Def.Key == TEXT("lander")) ? WW3CombatRules::SmokeLanderRadiusUU : WW3CombatRules::SmokeRadiusUU;
    GM->SpawnSmokeZone(GetActorLocation(), Radius, WW3CombatRules::SmokeDurationSec);
    GM->PushFloatingCombatText(TEXT("SMOKE SCREEN!"), GetActorLocation() + FVector(0, 0, VisualHeight + 60.f), FLinearColor(0.76f, 0.86f, 0.96f, 1.f), 1.6f);
    return true;
}

bool AWW3Entity::ToggleRepair()
{
    if (!IsBuilding() || !IsAlive() || !bConstructed) return false;
    bIsRepairing = !bIsRepairing;
    return bIsRepairing;
}

void AWW3Entity::ClearVehicleCrit(EWW3VehicleCritType Crit)
{
    const uint8 Bit = WW3CombatConst::CritBit(Crit);
    if ((VehicleCritsMask & Bit) == 0) return;
    VehicleCritsMask &= ~Bit;
    if (Crit == EWW3VehicleCritType::DriverKilled)
    {
        DriverStunTimer = 0.f;
    }
    FWW3CombatMechanics::PushCombatWorldText(
        GetWorld(),
        GetActorLocation() + FVector(0.f, 0.f, VisualHeight + 62.f),
        FString::Printf(TEXT("Repaired: %s"), *FWW3CombatMechanics::GetVehicleCritLabel(Crit)),
        FLinearColor(0.32f, 0.94f, 0.48f, 1.f),
        1.8f);
}

void AWW3Entity::ApplyFieldRepair(float RepairHP, float CritRepairSeconds)
{
    if (!IsAlive() || RepairHP <= 0.f) return;
    Health = FMath::Min(MaxHealth, Health + RepairHP);

    if (Def.Category == EWW3Category::Vehicle && VehicleCritsMask != 0 && CritRepairSeconds > 0.f)
    {
        CritRepairAccumSec += CritRepairSeconds;
        while (VehicleCritsMask != 0 && CritRepairAccumSec >= WW3CombatConst::CritRepairIntervalSec)
        {
            CritRepairAccumSec -= WW3CombatConst::CritRepairIntervalSec;
            static const EWW3VehicleCritType Order[4] = {
                EWW3VehicleCritType::Immobilized,
                EWW3VehicleCritType::MainGunDestroyed,
                EWW3VehicleCritType::EngineDamaged,
                EWW3VehicleCritType::DriverKilled
            };
            for (EWW3VehicleCritType C : Order)
            {
                if (HasVehicleCrit(C))
                {
                    ClearVehicleCrit(C);
                    break;
                }
            }
        }
        if (Health >= MaxHealth - 1.f && VehicleCritsMask != 0)
        {
            static const EWW3VehicleCritType Order[4] = {
                EWW3VehicleCritType::Immobilized,
                EWW3VehicleCritType::MainGunDestroyed,
                EWW3VehicleCritType::EngineDamaged,
                EWW3VehicleCritType::DriverKilled
            };
            for (EWW3VehicleCritType C : Order) ClearVehicleCrit(C);
            CritRepairAccumSec = 0.f;
        }
    }
    else if (VehicleCritsMask == 0)
    {
        CritRepairAccumSec = 0.f;
    }
}

bool AWW3Entity::BeginSell()
{
    if (!IsBuilding() || !IsAlive() || bIsSelling) return false;
    bIsSelling = true;
    SellTimer = 3.0f;
    bIsRepairing = false;
    Queue.Reset();
    return true;
}

bool AWW3Entity::ApplyVehicleKit(EWW3VehicleKit NewKit)
{
    if (IsBuilding() || Def.Category != EWW3Category::Vehicle || VehicleKit == NewKit) return false;
    VehicleKit = NewKit;
    if (NewKit == EWW3VehicleKit::HeavyArmor)
    {
        MaxHealth *= 1.12f;
        Health = FMath::Min(MaxHealth, Health + MaxHealth * 0.12f);
    }
    else if (NewKit == EWW3VehicleKit::HeavyMineRoller)
    {
        MaxHealth *= 1.08f;
        Health = FMath::Min(MaxHealth, Health + MaxHealth * 0.08f);
    }
    if (GM)
    {
        const TCHAR* Tag = (NewKit == EWW3VehicleKit::DozerBlade) ? TEXT("DOZER KIT")
            : ((NewKit == EWW3VehicleKit::SlatCage) ? TEXT("SLAT CAGE")
            : ((NewKit == EWW3VehicleKit::HeavyMineRoller) ? TEXT("MINE ROLLER") : TEXT("HEAVY ARMOR")));
        GM->PushFloatingCombatText(Tag, GetActorLocation() + FVector(0, 0, VisualHeight + 70.f), FLinearColor(0.96f, 0.82f, 0.30f, 1.f), 1.8f);
    }
    RebuildAttachmentVisuals();
    return true;
}

bool AWW3Entity::ApplyInfantryKit(EWW3InfantryKit NewKit)
{
    if (IsBuilding() || Def.Category != EWW3Category::Infantry || NewKit == EWW3InfantryKit::None || InfantryKit == NewKit)
    {
        return false;
    }
    InfantryKit = NewKit;
    if (GM)
    {
        const TCHAR* Tag = (NewKit == EWW3InfantryKit::Thermobaric) ? TEXT("THERMOBARIC KIT")
            : ((NewKit == EWW3InfantryKit::AntiDrone) ? TEXT("ANTI-DRONE KIT") : TEXT("ANTI-TANK KIT"));
        GM->PushFloatingCombatText(Tag, GetActorLocation() + FVector(0, 0, VisualHeight + 70.f), FLinearColor(0.98f, 0.72f, 0.24f, 1.f), 1.8f);
    }
    return true;
}

bool AWW3Entity::ApplyRoofTurret(EWW3RoofTurret NewTurret)
{
    if (IsBuilding() || Def.Category != EWW3Category::Vehicle || RoofTurret == NewTurret) return false;
    RoofTurret = NewTurret;
    if (NewTurret == EWW3RoofTurret::SAM)
    {
        Def.Weapon.AntiAir = FMath::Max(Def.Weapon.AntiAir, 2);
    }
    else if (NewTurret == EWW3RoofTurret::Bunker)
    {
        MaxHealth *= 1.15f;
        Health = FMath::Min(MaxHealth, Health + MaxHealth * 0.15f);
    }
    if (GM)
    {
        const TCHAR* Tag = (NewTurret == EWW3RoofTurret::SAM) ? TEXT("ROOF: SAM POD") : (NewTurret == EWW3RoofTurret::Bunker ? TEXT("ROOF: BUNKER") : TEXT("ROOF: TOWER"));
        GM->PushFloatingCombatText(Tag, GetActorLocation() + FVector(0, 0, VisualHeight + 80.f), FLinearColor(0.36f, 0.90f, 0.98f, 1.f), 1.8f);
    }
    RebuildAttachmentVisuals();
    return true;
}

void AWW3Entity::RebuildAttachmentVisuals()
{
    for (UStaticMeshComponent* C : AttachmentParts)
    {
        if (IsValid(C)) C->DestroyComponent();
    }
    AttachmentParts.Reset();
    if (!GM || !ModelPivot) return;

    // Prefer BaseMaterial (which exposes Color parameter) for tinted vehicle armor plates so kits never render pitch-black!
    UMaterialInterface* KitMat = GM->BaseMaterial.Get() ? GM->BaseMaterial.Get() : GM->GetMilContainerMaterial();
    auto AddPart = [&](UStaticMesh* Mesh, const FVector& RelLoc, const FRotator& RelRot, const FVector& RelScale, const FLinearColor& Tint)
    {
        if (!Mesh || Mesh == GM->PlaneMesh) return;
        // Clamp BasicShape plate proportions strictly inside hull silhouette so no tall vertical dark plane/slab can ever appear
        const FVector SafeScale(
            FMath::Clamp(static_cast<float>(RelScale.X), 0.04f, 3.6f),
            FMath::Clamp(static_cast<float>(RelScale.Y), 0.04f, 3.6f),
            FMath::Clamp(static_cast<float>(RelScale.Z), 0.04f, 0.36f));
        UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this);
        Comp->SetupAttachment(ModelPivot);
        Comp->SetStaticMesh(Mesh);
        Comp->SetRelativeLocation(RelLoc);
        Comp->SetRelativeRotation(RelRot);
        Comp->SetRelativeScale3D(SafeScale);
        Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Comp->CastShadow = true;
        Comp->SetReceivesDecals(false);
        if (KitMat)
        {
            if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(KitMat, this))
            {
                MID->SetVectorParameterValue(TEXT("FactionColor"), Tint);
                MID->SetVectorParameterValue(TEXT("Color"), Tint);
                MID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.55f);
                Comp->SetMaterial(0, MID);
            }
        }
        Comp->RegisterComponent();
        AttachmentParts.Add(Comp);
    };

    const float R = VisualRadius;
    const float H = VisualHeight;

    auto AddRealRoofModel = [&](const TCHAR* AssetPath, float TargetSpanUU, const FVector& RelLoc, const FRotator& RelRot)
    {
        UStaticMesh* M = GM->ResolveMesh(AssetPath, NAME_None);
        if (!M) return false;
        const FBox B = M->GetBounds().GetBox();
        const FVector Sz = B.GetSize();
        const float MaxD = FMath::Max3<float>(static_cast<float>(Sz.X), static_cast<float>(Sz.Y), FMath::Max<float>(static_cast<float>(Sz.Z), 1.f));
        float S = FMath::Clamp(TargetSpanUU / MaxD, 0.05f, 8.f);
        if (Sz.Z > 1.f && static_cast<float>(Sz.Z) * S > H * 0.75f)
        {
            S = (H * 0.75f) / static_cast<float>(Sz.Z);
        }
        UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this);
        Comp->SetupAttachment(ModelPivot);
        Comp->SetStaticMesh(M);
        Comp->SetRelativeLocation(RelLoc + FVector(0.f, 0.f, -static_cast<float>(B.Min.Z) * S));
        Comp->SetRelativeRotation(RelRot);
        Comp->SetRelativeScale3D(FVector(S));
        Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Comp->CastShadow = true;
        Comp->SetReceivesDecals(false);
        Comp->RegisterComponent();
        AttachmentParts.Add(Comp);
        return true;
    };

    // 1. Sleek low-profile metallic 3D Vehicle Field Kits (hull-hugging proportions, zero vertical slabs!)
    if (VehicleKit == EWW3VehicleKit::DozerBlade)
    {
        // Low-profile angled steel plow blade & slim push-arms
        AddPart(GM->CubeMesh, FVector(R * 0.86f, 0.f, H * 0.14f), FRotator(-24.f, 0.f, 0.f), FVector(0.08f, FMath::Clamp(R * 0.0085f, 1.4f, 3.4f), FMath::Clamp(H * 0.0018f, 0.28f, 0.52f)), FLinearColor(0.32f, 0.31f, 0.26f, 1.f));
        AddPart(GM->CubeMesh, FVector(R * 0.70f, -R * 0.34f, H * 0.13f), FRotator(0.f, 0.f, 0.f), FVector(0.30f, 0.05f, 0.06f), FLinearColor(0.22f, 0.22f, 0.20f, 1.f));
        AddPart(GM->CubeMesh, FVector(R * 0.70f,  R * 0.34f, H * 0.13f), FRotator(0.f, 0.f, 0.f), FVector(0.30f, 0.05f, 0.06f), FLinearColor(0.22f, 0.22f, 0.20f, 1.f));
    }
    else if (VehicleKit == EWW3VehicleKit::SlatCage)
    {
        // Low-profile olive-drab steel side skirt rails hugging hull flanks (zero tall vertical dark slabs!)
        AddPart(GM->CubeMesh, FVector(0.f, -R * 0.48f, H * 0.24f), FRotator::ZeroRotator, FVector(FMath::Clamp(R * 0.0080f, 1.4f, 3.0f), 0.06f, FMath::Clamp(H * 0.0012f, 0.18f, 0.32f)), FLinearColor(0.38f, 0.39f, 0.31f, 1.f));
        AddPart(GM->CubeMesh, FVector(0.f,  R * 0.48f, H * 0.24f), FRotator::ZeroRotator, FVector(FMath::Clamp(R * 0.0080f, 1.4f, 3.0f), 0.06f, FMath::Clamp(H * 0.0012f, 0.18f, 0.32f)), FLinearColor(0.38f, 0.39f, 0.31f, 1.f));
        AddPart(GM->CubeMesh, FVector(-R * 0.68f, 0.f, H * 0.26f), FRotator::ZeroRotator, FVector(0.06f, FMath::Clamp(R * 0.0072f, 1.2f, 2.6f), FMath::Clamp(H * 0.0012f, 0.18f, 0.32f)), FLinearColor(0.38f, 0.39f, 0.31f, 1.f));
    }
    else if (VehicleKit == EWW3VehicleKit::HeavyArmor)
    {
        // Contoured low-profile ERA / composite side skirt plates
        AddPart(GM->CubeMesh, FVector(R * 0.06f, -R * 0.48f, H * 0.24f), FRotator(0.f, 0.f, -6.f), FVector(FMath::Clamp(R * 0.0082f, 1.4f, 3.0f), 0.08f, FMath::Clamp(H * 0.0012f, 0.18f, 0.32f)), FLinearColor(0.40f, 0.40f, 0.32f, 1.f));
        AddPart(GM->CubeMesh, FVector(R * 0.06f,  R * 0.48f, H * 0.24f), FRotator(0.f, 0.f,  6.f), FVector(FMath::Clamp(R * 0.0082f, 1.4f, 3.0f), 0.08f, FMath::Clamp(H * 0.0012f, 0.18f, 0.32f)), FLinearColor(0.40f, 0.40f, 0.32f, 1.f));
    }
    else if (VehicleKit == EWW3VehicleKit::HeavyMineRoller)
    {
        // Heavy twin steel mine-roller drums mounted on front push-arms
        AddPart(GM->CylinderMesh, FVector(R * 0.96f, -R * 0.32f, H * 0.15f), FRotator(0.f, 0.f, 90.f), FVector(0.32f, 0.32f, 0.36f), FLinearColor(0.28f, 0.28f, 0.25f, 1.f));
        AddPart(GM->CylinderMesh, FVector(R * 0.96f,  R * 0.32f, H * 0.15f), FRotator(0.f, 0.f, 90.f), FVector(0.32f, 0.32f, 0.36f), FLinearColor(0.28f, 0.28f, 0.25f, 1.f));
        AddPart(GM->CubeMesh, FVector(R * 0.72f, -R * 0.32f, H * 0.15f), FRotator::ZeroRotator, FVector(0.36f, 0.06f, 0.06f), FLinearColor(0.22f, 0.22f, 0.20f, 1.f));
        AddPart(GM->CubeMesh, FVector(R * 0.72f,  R * 0.32f, H * 0.15f), FRotator::ZeroRotator, FVector(0.36f, 0.06f, 0.06f), FLinearColor(0.22f, 0.22f, 0.20f, 1.f));
    }

    // 2. Authentic BakedModels Modular Roof Turrets (sam, b_turret, b_radar)
    if (RoofTurret == EWW3RoofTurret::SAM)
    {
        AddRealRoofModel(TEXT("/Game/Assets/BakedModels/sam/sam/StaticMeshes/sam"), R * 0.72f, FVector(-R * 0.10f, 0.f, H * 0.78f), FRotator::ZeroRotator);
    }
    else if (RoofTurret == EWW3RoofTurret::Bunker)
    {
        AddRealRoofModel(TEXT("/Game/Assets/BakedModels/b_turret/b_turret/StaticMeshes/b_turret"), R * 0.78f, FVector(-R * 0.06f, 0.f, H * 0.76f), FRotator::ZeroRotator);
    }
    else if (RoofTurret == EWW3RoofTurret::Tower)
    {
        AddRealRoofModel(TEXT("/Game/Assets/BakedModels/b_radar/b_radar/StaticMeshes/b_radar"), R * 0.74f, FVector(-R * 0.10f, 0.f, H * 0.76f), FRotator::ZeroRotator);
    }
}

void AWW3Entity::SetDisabled(float Seconds)
{
    DisabledTimer = FMath::Max(DisabledTimer, Seconds);
    if (GM)
    {
        GM->PushFloatingCombatText(FString::Printf(TEXT("DISABLED %.0fs"), Seconds), GetActorLocation() + FVector(0, 0, VisualHeight + 60.f), FLinearColor(0.45f, 0.78f, 1.f, 1.f), 1.8f);
    }
}

void AWW3Entity::RevealStealth(float Seconds)
{
    StealthRevealTimer = FMath::Max(StealthRevealTimer, Seconds);
}

void AWW3Entity::ConvertToTeam(int32 NewTeam)
{
    if (Team == NewTeam || !GM) return;
    Team = NewTeam;
    SetSelected(false);
    AttackTarget = nullptr;
    const float ConvSelAlpha = GM->bIsAuthoredMap ? 0.42f : 0.62f;
    FactionRingColor = (Team == 0)
        ? (Def.IsForceCommanderUnit() ? FLinearColor(0.86f, 0.72f, 0.24f, ConvSelAlpha) : FLinearColor(0.18f, 0.78f, 0.42f, ConvSelAlpha))
        : FLinearColor(0.76f, 0.20f, 0.16f, ConvSelAlpha);
    if (RingMID) RingMID->SetVectorParameterValue(TEXT("Color"), FactionRingColor);
    if (LeaderAuraMID)
    {
        const FLinearColor AuraCol = (Team == 0)
            ? FLinearColor(0.86f, 0.68f, 0.22f, GM->bIsAuthoredMap ? 0.32f : 0.72f)
            : FLinearColor(0.72f, 0.22f, 0.14f, GM->bIsAuthoredMap ? 0.30f : 0.68f);
        LeaderAuraMID->SetVectorParameterValue(TEXT("Color"), AuraCol);
    }
    GM->PushFloatingCombatText(IsBuilding() ? TEXT("BUILDING CAPTURED!") : TEXT("VEHICLE HIJACKED!"), GetActorLocation() + FVector(0, 0, VisualHeight + 80.f), FLinearColor(0.24f, 0.96f, 0.52f, 1.f), 2.4f);
}

bool AWW3Entity::TryBoardInto(AWW3Entity* Container, FString* OutMsg)
{
    if (!Container || !Container->IsAlive() || Container->Team != Team || IsBuilding() || !GM) return false;
    if (Container->Def.bTunnelNetwork || Container->Def.bMountainFortress)
    {
        FWW3TeamState* TS = GM->GetTeam(Team);
        const int32 MaxCap = Container->Def.bMountainFortress ? 12 : 8;
        if (!TS || TS->TunnelStoredUnitKeys.Num() >= MaxCap) { if (OutMsg) *OutMsg = TEXT("Tunnel Network full"); return false; }
        TS->TunnelStoredUnitKeys.Add(Def.Key);
        GM->PushFloatingCombatText(TEXT("ENTERED TUNNEL"), Container->GetActorLocation() + FVector(0, 0, Container->VisualHeight), FLinearColor(0.96f, 0.80f, 0.28f, 1.f), 1.6f);
        bDead = true;
        SetSelected(false);
        SetActorHiddenInGame(true);
        SetActorEnableCollision(false);
        SetLifeSpan(0.05f);
        return true;
    }
    if (Container->Def.TransportCapacity > 0)
    {
        if (Def.Category == EWW3Category::Vehicle && !Container->Def.bCarryVehicles) { if (OutMsg) *OutMsg = TEXT("Transport carries infantry only"); return false; }
        if (Container->CarriedUnitKeys.Num() >= Container->Def.TransportCapacity) { if (OutMsg) *OutMsg = TEXT("Transport full"); return false; }
        Container->CarriedUnitKeys.Add(Def.Key);
        GM->PushFloatingCombatText(FString::Printf(TEXT("BOARDED (%d/%d)"), Container->CarriedUnitKeys.Num(), Container->Def.TransportCapacity), Container->GetActorLocation() + FVector(0, 0, Container->VisualHeight), FLinearColor(0.34f, 0.88f, 0.98f, 1.f), 1.6f);
        bDead = true;
        SetSelected(false);
        SetActorHiddenInGame(true);
        SetActorEnableCollision(false);
        SetLifeSpan(0.05f);
        return true;
    }
    if (Container->IsBuilding() && Def.Category == EWW3Category::Infantry && FWW3CombatMechanics::IsGarrisonableActor(Container))
    {
        return EnterGarrison(Container, OutMsg);
    }
    return false;
}

int32 AWW3Entity::UnloadCarriedUnits(const FVector& DropLoc)
{
    if (!GM) return 0;
    if (IsBuilding() && GM->GetGarrisonOccupantCount(this) > 0)
    {
        return GM->EvictAllGarrisonedFrom(this, false);
    }
    TArray<FName>* Pool = nullptr;
    if (Def.bTunnelNetwork || Def.bMountainFortress)
    {
        if (FWW3TeamState* TS = GM->GetTeam(Team)) Pool = &TS->TunnelStoredUnitKeys;
    }
    else if (Def.TransportCapacity > 0)
    {
        Pool = &CarriedUnitKeys;
    }
    if (!Pool || Pool->Num() == 0) return 0;

    int32 Count = 0;
    for (const FName& UK : *Pool)
    {
        const float Ang = Count * 1.15f;
        const FVector Pt = DropLoc + FVector(FMath::Cos(Ang) * 320.f, FMath::Sin(Ang) * 320.f, 0.f);
        if (GM->SpawnEntity(Team, UK, false, Pt, true, Team == 0 ? 0.f : 180.f)) ++Count;
    }
    Pool->Reset();
    GM->PushFloatingCombatText(FString::Printf(TEXT("DEPLOYED %d UNIT(S)"), Count), DropLoc + FVector(0, 0, 140.f), FLinearColor(0.32f, 0.94f, 0.56f, 1.f), 1.8f);
    return Count;
}

bool AWW3Entity::TryExecuteSpyJob(AWW3Entity* Target, FString* OutMsg)
{
    if (!Def.bSpy || !Target || !Target->IsAlive() || !GM || !GM->AreEnemies(Team, Target->Team)) return false;
    if (SpecialCooldown > 0.f) { if (OutMsg) *OutMsg = FString::Printf(TEXT("Spy recovering (%.0fs)"), SpecialCooldown); return false; }

    FWW3TeamState* MyT = GM->GetTeam(Team);
    FWW3TeamState* FoeT = GM->GetTeam(Target->Team);
    if (!MyT || !FoeT) return false;

    RevealStealth(12.f);
    SpecialCooldown = 25.f;

    switch (ActiveSpyJob)
    {
    case EWW3SpyJob::StealFunds:
        if (!Target->IsBuilding()) { if (OutMsg) *OutMsg = TEXT("Steal Funds requires an enemy building/HQ"); return false; }
        {
            const float Stolen = FMath::Clamp(FoeT->Funds * 0.15f, 300.f, 2000.f);
            FoeT->Funds = FMath::Max(0.f, FoeT->Funds - Stolen);
            MyT->Funds += Stolen;
            GM->PushFloatingCombatText(FString::Printf(TEXT("STOLE $%.0f!"), Stolen), Target->GetActorLocation() + FVector(0, 0, Target->VisualHeight), FLinearColor(0.30f, 0.96f, 0.48f, 1.f), 2.4f);
            if (OutMsg) *OutMsg = FString::Printf(TEXT("INFILTRATOR: Stole $%.0f from enemy treasury!"), Stolen);
            return true;
        }
    case EWW3SpyJob::StealResearch:
        if (!Target->IsBuilding()) { if (OutMsg) *OutMsg = TEXT("Steal Research requires an enemy tech/production building"); return false; }
        MyT->UpgradeDamageMult *= 1.10f;
        MyT->UpgradeHPMult *= 1.08f;
        GM->PushFloatingCombatText(TEXT("TECH STOLEN! (+10% DMG)"), Target->GetActorLocation() + FVector(0, 0, Target->VisualHeight), FLinearColor(0.36f, 0.86f, 0.98f, 1.f), 2.4f);
        if (OutMsg) *OutMsg = TEXT("INFILTRATOR: Stole enemy weapons research (+10% DMG, +8% HP)!");
        return true;
    case EWW3SpyJob::Sabotage:
        if (!Target->IsBuilding()) { if (OutMsg) *OutMsg = TEXT("Sabotage requires an enemy building"); return false; }
        Target->SetDisabled(75.f);
        if (OutMsg) *OutMsg = FString::Printf(TEXT("INFILTRATOR: Sabotaged %s (offline 75s)!"), *Target->Def.Name);
        return true;
    case EWW3SpyJob::CaptureBuilding:
        if (!Target->IsBuilding() || Target->Def.Key == TEXT("hq")) { if (OutMsg) *OutMsg = TEXT("Target a non-HQ enemy building to Capture"); return false; }
        Target->ConvertToTeam(Team);
        if (OutMsg) *OutMsg = FString::Printf(TEXT("INFILTRATOR: Captured %s (enemy faction tech retained)!"), *Target->Def.Name);
        return true;
    case EWW3SpyJob::HijackUnit:
        if (Target->IsBuilding() || Target->Def.Category == EWW3Category::Infantry) { if (OutMsg) *OutMsg = TEXT("Target an enemy vehicle, ship, or carrier to Hijack"); return false; }
        Target->ConvertToTeam(Team);
        if (OutMsg) *OutMsg = FString::Printf(TEXT("INFILTRATOR: Hijacked enemy %s!"), *Target->Def.Name);
        return true;
    }
    return false;
}

bool AWW3Entity::TryActivateUnitSpecial(const FVector& TargetLoc, FString* OutMsg)
{
    if (!GM || !IsAlive() || IsDisabled()) return false;
    if (SpecialCooldown > 0.f) { if (OutMsg) *OutMsg = FString::Printf(TEXT("Ability ready in %.0fs"), SpecialCooldown); return false; }

    if (Def.bDroneCarrier)
    {
        return GM->LaunchDroneWave5x(this, TargetLoc, OutMsg);
    }
    if (Def.bAircraftCarrier)
    {
        return GM->LaunchCarrierAirWing(this, TargetLoc, OutMsg);
    }
    if (Def.bSubmarine)
    {
        const int32 Found = GM->TriggerSonarPing(this, 3400.f);
        SpecialCooldown = 18.f;
        if (OutMsg) *OutMsg = Found > 0 ? FString::Printf(TEXT("SONAR PING: Revealed %d stealth contact(s)!"), Found) : TEXT("Sonar ping: no contacts.");
        return true;
    }
    if (Def.bEWJammer)
    {
        const int32 Jammed = GM->TriggerEWJamPulse(this, 2900.f);
        SpecialCooldown = 26.f;
        if (OutMsg) *OutMsg = FString::Printf(TEXT("EW JAM PULSE: Disrupted %d enemy unit(s)!"), Jammed);
        return true;
    }
    if (Def.Category == EWW3Category::Naval && Def.Key == TEXT("ship"))
    {
        return GM->LaunchNavalBarrage(this, TargetLoc, OutMsg);
    }
    return false;
}

bool AWW3Entity::CancelLastQueueItem(float& OutRefund)
{
    OutRefund = 0.f;
    if (!IsBuilding() || Queue.Num() == 0 || !GM) return false;
    const FWW3ProductionItem Last = Queue.Pop();
    const FWW3FactionDef* F = GM->GetTeamFaction(Team);
    const FWW3EntityDef* U = F ? F->Units.Find(Last.UnitKey) : nullptr;
    if (U && F)
    {
        FWW3TeamState* T = GM->GetTeam(Team);
        float ModCost = 1.f;
        if (T)
        {
            if (U->Category == EWW3Category::Infantry) ModCost = T->ActiveMods.InfantryCostMult;
            else if (U->Category == EWW3Category::Vehicle) ModCost = T->ActiveMods.VehicleCostMult;
        }
        OutRefund = U->CostFunds * F->CostMod * FMath::Max(0.25f, ModCost);
        if (T) T->Funds += OutRefund;
    }
    return true;
}

void AWW3Entity::OrderRetreat()
{
    if (IsBuilding() || !GM) return;
    ClearWaypointQueue();
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bEngagingMassTarget = false;
    PendingGarrisonTarget.Reset();
    bHasCoverSnapSlots = false;
    bHasPendingCoverSprint = false;
    if (bInGarrison) ExitGarrison();
    bInDugout = false;
    CurrentCover = EWW3CoverLevel::None;
    SyncCoverStateEnum();
    AttackTarget = nullptr;
    BuildSite = nullptr;
    RepairBuildingTarget.Reset();
    bPlayerRetreating = true;
    RoutTimer = 0.f;
    if (AWW3Entity* HQ = GM->FindHQ(Team))
    {
        UWorld* W = GetWorld();
        const float Rx = AWW3GameMode::SimRandRange(W, -750.f, 750.f);
        const float Ry = AWW3GameMode::SimRandRange(W, -750.f, 750.f);
        MoveTarget = HQ->GetActorLocation() + FVector(Rx, Ry, 0.f);
        MoveTarget.Z = BaseZ;
        bHasMove = true;
        bAttackMove = false;
        bHasLastPursuitTargetPos = false;
        ResetPathProgressTracking();
        RequestPathTo(MoveTarget, true);
    }
}

void AWW3Entity::TriggerMoraleRout()
{
    if (IsBuilding() || !GM) return;
    ClearWaypointQueue();
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bEngagingMassTarget = false;
    PendingGarrisonTarget.Reset();
    bHasCoverSnapSlots = false;
    bHasPendingCoverSprint = false;
    if (bInGarrison) ExitGarrison();
    bInDugout = false;
    CurrentCover = EWW3CoverLevel::None;
    SyncCoverStateEnum();
    AttackTarget = nullptr;
    BuildSite = nullptr;
    RepairBuildingTarget.Reset();
    bPlayerRetreating = false;
    RoutTimer = 6.0f;
    if (AWW3Entity* HQ = GM->FindHQ(Team))
    {
        UWorld* W = GetWorld();
        const float Rx = AWW3GameMode::SimRandRange(W, -750.f, 750.f);
        const float Ry = AWW3GameMode::SimRandRange(W, -750.f, 750.f);
        MoveTarget = HQ->GetActorLocation() + FVector(Rx, Ry, 0.f);
        MoveTarget.Z = BaseZ;
        bHasMove = true;
        bAttackMove = false;
        bHasLastPursuitTargetPos = false;
        ResetPathProgressTracking();
        RequestPathTo(MoveTarget, true);
    }
}

void AWW3Entity::TriggerCrewBailOut()
{
    if (bAbandoned || IsBuilding() || !GM) return;
    bAbandoned = true;
    bPlayerRetreating = false;
    RoutTimer = 0.f;
    ReCrewProgress = 0.f;
    ReCrewTeam = -1;
    OrderStop();

    const FVector BailOffset = GetActorRightVector().GetSafeNormal2D() * (VisualRadius + 140.f);
    const FVector SpawnLoc = GetActorLocation() + BailOffset;
    if (AWW3Entity* Crew = GM->SpawnEntity(Team, TEXT("inf"), false, SpawnLoc, true, static_cast<float>(GetActorRotation().Yaw)))
    {
        Crew->Health = FMath::Max(15.f, Crew->MaxHealth * 0.35f);
        Crew->TriggerMoraleRout();
    }
    GM->PushFloatingCombatText(TEXT("CREW BAILED OUT!"), GetActorLocation() + FVector(0.f, 0.f, VisualHeight + 82.f), FLinearColor(1.f, 0.56f, 0.16f, 1.f), 2.4f);
}

void AWW3Entity::OrderBuild(AWW3Entity* Site)
{
    ClearWaypointQueue();
    bPlayerRetreating = false;
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bEngagingMassTarget = false;
    RepairBuildingTarget.Reset();
    BuildSite = Site;
    if (Site)
    {
        MoveTarget = ResolvePerimeterApproachPoint(Site->GetActorLocation(), Site->VisualRadius);
        bHasMove = true;
        bAttackMove = false;
        bHasLastPursuitTargetPos = false;
        ResetPathProgressTracking();
        RequestPathTo(MoveTarget, false);
    }
}

void AWW3Entity::OrderRepairBuilding(AWW3Entity* FriendlyBld)
{
    if (IsBuilding() || !IsAlive() || !FriendlyBld || !FriendlyBld->IsAlive() || !FriendlyBld->IsBuilding()) return;
    if (!FriendlyBld->bConstructed)
    {
        OrderBuild(FriendlyBld);
        return;
    }
    ClearWaypointQueue();
    bPlayerRetreating = false;
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bEngagingMassTarget = false;
    AttackTarget = nullptr;
    bExplicitAttackOrder = false;
    BuildSite = nullptr;
    RepairBuildingTarget = FriendlyBld;
    if (FriendlyBld->Health < FriendlyBld->MaxHealth)
    {
        FriendlyBld->bIsRepairing = true;
    }
    MoveTarget = ResolvePerimeterApproachPoint(FriendlyBld->GetActorLocation(), FriendlyBld->VisualRadius);
    bHasMove = true;
    bAttackMove = false;
    bHasLastPursuitTargetPos = false;
    ResetPathProgressTracking();
    RequestPathTo(MoveTarget, false);
    if (Team == 0 && GM && !GM->bInMainMenu)
    {
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayBarkByName(FactionKey, TEXT("move"),
                FriendlyBld->GetActorLocation(), static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.90f);
        }
    }
}

EWW3NavDomain AWW3Entity::GetNavDomain() const
{
    if (Def.Category == EWW3Category::Aircraft) return EWW3NavDomain::Aircraft;
    if (Def.Category == EWW3Category::Naval)    return EWW3NavDomain::Naval;
    if (Def.Category == EWW3Category::Infantry) return EWW3NavDomain::Infantry;
    return EWW3NavDomain::GroundVehicle;
}

void AWW3Entity::ResetPathProgressTracking()
{
    BestGoalDist = TNumericLimits<float>::Max();
    NoProgressTimer = 0.f;
    StuckEscalation = 0;
    StuckAccum = 0.f;
    StuckCheckPos = GetActorLocation();
    GroupBlockTimer = 0.f;
    PrevTickGoalDist = 0.f;
    bHasPrevTickGoalDist = false;
}

FVector AWW3Entity::ResolvePerimeterApproachPoint(const FVector& TargetCenter, float TargetRadiusUU) const
{
    const FVector MyLoc = GetActorLocation();
    const EWW3NavDomain NavDom = GetNavDomain();
    const float SelfAgentRadius = GetPathAgentRadiusUU();
    if (UWorld* W = GetWorld())
    {
        if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>();
            PathSys && PathSys->IsGridBuilt() && NavDom != EWW3NavDomain::Aircraft)
        {
            FVector Perim = PathSys->FindNearestBuildingPerimeterPoint(MyLoc, TargetCenter, TargetRadiusUU, NavDom, SelfAgentRadius);
            Perim.Z = BaseZ;
            return Perim;
        }
    }
    const FVector Dir = (MyLoc - TargetCenter).GetSafeNormal2D();
    FVector Fallback = TargetCenter + (Dir.IsNearlyZero() ? FVector(1.f, 0.f, 0.f) : Dir) * (TargetRadiusUU + 180.f);
    Fallback.Z = BaseZ;
    return Fallback;
}

void AWW3Entity::RequestPathTo(const FVector& DestWorld, bool bAvoidThreat)
{
    PathWaypoints.Reset();
    PathWaypointIdx = 0;
    PathReplanTimer = 1.6f;
    bLastAvoidThreat = bAvoidThreat;

    UWorld* W = GetWorld();
    const EWW3NavDomain Dom = GetNavDomain();
    if (!W || Dom == EWW3NavDomain::Aircraft)
    {
        PathWaypoints.Add(DestWorld);
        return;
    }
    if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
    {
        const float SelfAgentRadius = GetPathAgentRadiusUU();
        const FVector MyLoc = GetActorLocation();
        const FVector SafeDest = PathSys->ClampToNearestTraversableForStart(MyLoc, DestWorld, Dom, SelfAgentRadius);
        const bool bPureMove = (bHasMove && !AttackTarget.IsValid() && !bForceFireGround && !bForceFireEntity);
        if (bPureMove)
        {
            MoveTarget.X = SafeDest.X;
            MoveTarget.Y = SafeDest.Y;
        }
        const bool bFound = PathSys->FindPath(MyLoc, SafeDest, Dom, PathWaypoints, Team, bAvoidThreat, SelfAgentRadius);
        PathNavGen = PathSys->GetNavGeneration();

        // NEVER fall back to raw unclamped DestWorld when FindPath fails or returns empty!
        if (!bFound || PathWaypoints.IsEmpty())
        {
            PathWaypoints.Reset();
            const float DistToSafe = static_cast<float>(FVector::Dist2D(MyLoc, SafeDest));
            if (DistToSafe > 75.f && PathSys->IsSegmentTraversable(MyLoc, SafeDest, Dom, SelfAgentRadius))
            {
                PathWaypoints.Add(SafeDest);
            }
            else if (bPureMove)
            {
                bHasMove = false;
                bPlayerRetreating = false;
                ResetPathProgressTracking();
                AdvanceWaypointQueue();
            }
        }
        return;
    }
    PathWaypoints.Add(DestWorld);
}

void AWW3Entity::BuildCompoundDressing(const FWW3FactionDef& Faction)
{
    if (!GM || !ModelPivot) return;
    // Authored desert maps provide their own grounded terrain, walls, and kit props: never spawn huge legacy concrete slabs/curbs!
    if (GM->bIsAuthoredMap) return;
    const float R = VisualRadius;
    const float H = VisualHeight;
    UMaterialInterface* ConcMat  = GM->GetConcreteMaterial() ? GM->GetConcreteMaterial() : GM->BaseMaterial.Get();
    UMaterialInterface* SteelMat = GM->GetMilContainerMaterial() ? GM->GetMilContainerMaterial() : GM->BaseMaterial.Get();

    auto AddProp = [&](UStaticMesh* Mesh, const FVector& RelLoc, const FRotator& RelRot, const FVector& RelScale, UMaterialInterface* Mat, const FLinearColor* Tint = nullptr) -> UStaticMeshComponent*
    {
        if (!Mesh) return nullptr;
        UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
        C->SetupAttachment(ModelPivot);
        C->SetStaticMesh(Mesh);
        C->SetRelativeLocation(RelLoc);
        C->SetRelativeRotation(RelRot);
        C->SetRelativeScale3D(RelScale);
        C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        C->CastShadow = true;
        C->SetCanEverAffectNavigation(false);
        C->SetReceivesDecals(false);
        if (Mat)
        {
            if (Tint)
            {
                if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Mat, this))
                {
                    MID->SetVectorParameterValue(TEXT("Color"), *Tint);
                    MID->SetVectorParameterValue(TEXT("TintColor"), *Tint);
                    MID->SetVectorParameterValue(TEXT("FactionColor"), *Tint);
                    MID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.85f);
                    C->SetMaterial(0, MID);
                }
            }
            else
            {
                const int32 NM = C->GetNumMaterials();
                for (int32 mi = 0; mi < NM; ++mi) C->SetMaterial(mi, Mat);
            }
        }
        C->RegisterComponent();
        CompoundProps.Add(C);
        return C;
    };

    // 1. Weathered concrete compound foundation pad (tightened to CoH TargetDim * 0.56 so buildings fill their pad authentically)
    const float TargetDim = FWW3ScaleTable::ResolveBuildingSizeCm(Def.Key, Def.Footprint);
    const float SlabHalf = FMath::Clamp(TargetDim * 0.56f, 320.f, 1500.f);
    AddProp(GM->CubeMesh, FVector(0.f, 0.f, -8.f), FRotator::ZeroRotator, FVector(SlabHalf * 2.f / 100.f, SlabHalf * 2.f / 100.f, 0.22f), ConcMat);

    // 2. Weathered CoH3 concrete perimeter curbs (using M_WW3_CoH3_Concrete instead of flat BasicShapeMaterial!)
    const FLinearColor TrimCol = FLinearColor(
        FMath::Clamp(Faction.Color.R * 0.68f, 0.08f, 0.72f),
        FMath::Clamp(Faction.Color.G * 0.68f, 0.08f, 0.72f),
        FMath::Clamp(Faction.Color.B * 0.68f, 0.08f, 0.72f),
        1.f);
    const float CurbLen = SlabHalf * 2.02f / 100.f;
    AddProp(GM->CubeMesh, FVector(0.f,  SlabHalf, 5.f), FRotator::ZeroRotator, FVector(CurbLen, 0.24f, 0.11f), ConcMat, &TrimCol);
    AddProp(GM->CubeMesh, FVector(0.f, -SlabHalf, 5.f), FRotator::ZeroRotator, FVector(CurbLen, 0.24f, 0.11f), ConcMat, &TrimCol);
    AddProp(GM->CubeMesh, FVector( SlabHalf, 0.f, 5.f), FRotator::ZeroRotator, FVector(0.24f, CurbLen, 0.11f), ConcMat, &TrimCol);
    AddProp(GM->CubeMesh, FVector(-SlabHalf, 0.f, 5.f), FRotator::ZeroRotator, FVector(0.24f, CurbLen, 0.11f), ConcMat, &TrimCol);

    // 3. Slender metallic flagpole with real waving 3D cloth faction flag texture!
    if (Def.Key != TEXT("turret") && Def.Key != TEXT("sam"))
    {
        const FVector PoleBase(SlabHalf * 0.78f, -SlabHalf * 0.78f, 0.f);
        const float PoleH = FMath::Clamp(H * 1.12f, 440.f, 780.f);
        AddProp(GM->CylinderMesh, PoleBase + FVector(0.f, 0.f, PoleH * 0.5f), FRotator::ZeroRotator, FVector(0.07f, 0.07f, PoleH / 100.f), SteelMat);
        UStaticMesh* WavingFlagMesh = GM->ResolveMesh(TEXT("/Game/Assets/Wave7/SM_WW3_Prop_WavingFlagBanner"), NAME_None);
        if (!WavingFlagMesh)
        {
            WavingFlagMesh = GM->ResolveMesh(TEXT("/Game/Assets/Wave7/SM_WW3_Prop_WavingFlagBanner/StaticMeshes/SM_WW3_Prop_WavingFlagBanner"), NAME_None);
        }
        bIsUsingWave7FlagMesh = (WavingFlagMesh != nullptr);
        UStaticMesh* FinalFlagMesh = bIsUsingWave7FlagMesh ? WavingFlagMesh : (GM->PlaneMesh ? GM->PlaneMesh.Get() : GM->CubeMesh.Get());
        UMaterialInterface* BannerMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_FlagBanner.M_WW3_FlagBanner"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!BannerMat) BannerMat = GM->BaseMaterial.Get() ? GM->BaseMaterial.Get() : SteelMat;
        const FVector FlagScale = bIsUsingWave7FlagMesh ? FVector(1.15f, 1.15f, 1.15f) : FVector(1.48f, 0.92f, 1.f);
        const FRotator FlagRot = bIsUsingWave7FlagMesh ? FRotator::ZeroRotator : FRotator(0.f, 0.f, 90.f);
        FlagBannerMesh = AddProp(FinalFlagMesh, PoleBase + FVector(-76.f, 0.f, PoleH - 56.f), FlagRot, FlagScale, BannerMat, &TrimCol);
        if (FlagBannerMesh)
        {
            FlagBannerMesh->CastShadow = false;
            if (UTexture2D* FlagTex = LoadCachedEntityFlagTexture(Faction.Key.ToString()))
            {
                if (UMaterialInstanceDynamic* FlagMID = Cast<UMaterialInstanceDynamic>(FlagBannerMesh->GetMaterial(0)))
                {
                    FlagMID->SetTextureParameterValue(TEXT("FlagTexture"), FlagTex);
                    FlagMID->SetTextureParameterValue(TEXT("Texture"), FlagTex);
                    FlagMID->SetTextureParameterValue(TEXT("BaseTexture"), FlagTex);
                    FlagMID->SetTextureParameterValue(TEXT("Albedo"), FlagTex);
                    FlagMID->SetTextureParameterValue(TEXT("MainTex"), FlagTex);
                    FlagMID->SetVectorParameterValue(TEXT("Color"), FLinearColor::White);
                    FlagMID->SetVectorParameterValue(TEXT("TintColor"), FLinearColor::White);
                    FlagMID->SetVectorParameterValue(TEXT("FactionColor"), FLinearColor::White);
                    FlagMID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.f);
                }
            }
        }
    }

    // 4. Compound perimeter dressing (sandbags, photogrammetry fuel drums, HQ radar dish)
    if (UStaticMesh* SB = GM->ResolveMesh(TEXT("/Game/Assets/BakedModels/sandbag/sandbag/StaticMeshes/sandbag"), NAME_None))
    {
        const float MaxE = FMath::Max3<float>((float)SB->GetBounds().BoxExtent.X, (float)SB->GetBounds().BoxExtent.Y, 1.f) * 2.f;
        const float S = 340.f / MaxE;
        AddProp(SB, FVector(SlabHalf * 0.88f,  SlabHalf * 0.48f, 4.f), FRotator(0.f, 90.f, 0.f), FVector(S), nullptr);
        AddProp(SB, FVector(SlabHalf * 0.88f, -SlabHalf * 0.42f, 4.f), FRotator(0.f, 90.f, 0.f), FVector(S), nullptr);
    }
    if (Def.Key == TEXT("hq"))
    {
        if (UStaticMesh* Radar = GM->ResolveMesh(TEXT("/Game/Assets/BakedModels/b_radar/b_radar/StaticMeshes/b_radar"), NAME_None))
        {
            const float MaxH = FMath::Max<float>((float)Radar->GetBounds().BoxExtent.Z * 2.f, 1.f);
            const float S = 440.f / MaxH;
            AddProp(Radar, FVector(-SlabHalf * 0.62f, -SlabHalf * 0.62f, 8.f), FRotator(0.f, 35.f, 0.f), FVector(S), nullptr);
        }
    }
    else if (Def.Key == TEXT("barracks") || Def.Key == TEXT("factory"))
    {
        UStaticMesh* Barrel = GM->ResolveMesh(TEXT("/Game/Assets/Photogrammetry/ph_Barrel_01/Barrel_01_1k/StaticMeshes/ph_Barrel_01"), NAME_None);
        if (!Barrel) Barrel = GM->ResolveMesh(TEXT("/Game/Assets/BakedModels/barrel/barrel/StaticMeshes/barrel"), NAME_None);
        if (Barrel)
        {
            const float MaxH = FMath::Max<float>((float)Barrel->GetBounds().BoxExtent.Z * 2.f, 1.f);
            const float S = 115.f / MaxH;
            const float MinZ = static_cast<float>(Barrel->GetBounds().GetBox().Min.Z) * S;
            AddProp(Barrel, FVector(-SlabHalf * 0.74f, SlabHalf * 0.72f, 4.f - MinZ), FRotator::ZeroRotator, FVector(S), nullptr);
            AddProp(Barrel, FVector(-SlabHalf * 0.62f, SlabHalf * 0.76f, 4.f - MinZ), FRotator(0.f, 40.f, 0.f), FVector(S), nullptr);
        }
    }
}

void AWW3Entity::ApplyBlastImpulse(const FVector& BlastCenter, float BlastRadiusUU, float ExplosiveYieldKg)
{
    if (IsBuilding() || !IsAlive()) return;
    FVector LinVel = FVector::ZeroVector;
    float PitchImp = 0.f, RollImp = 0.f;
    UWW3PhysicsSubsystem::ComputeBlastShockwave(BlastCenter, GetActorLocation(), BlastRadiusUU, ExplosiveYieldKg, VehiclePhys.MassTons, LinVel, PitchImp, RollImp);

    if (Def.Category == EWW3Category::Vehicle)
    {
        // Rock vehicle chassis realistically on its suspension springs away from blast direction!
        const FVector ToBlast = (BlastCenter - GetActorLocation()).GetSafeNormal2D();
        const float FwdDot   = FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToBlast);
        const float RightDot = FVector::DotProduct(GetActorRightVector().GetSafeNormal2D(), ToBlast);
        Suspension.PitchVel += (-FwdDot * PitchImp * 5.5f);
        Suspension.RollVel  += (RightDot * RollImp * 6.0f);
        Suspension.HeaveVel -= FMath::Clamp(ExplosiveYieldKg * 1.4f, 0.f, 45.f);
        CurrentVel2D += FVector2D(LinVel.X, LinVel.Y) * 0.35f;
    }
    else if (Def.Category == EWW3Category::Infantry && !bInDugout && !bInGarrison)
    {
        // Shockwave pushes exposed infantry & increases suppression steeply
        const bool bWasPinned = IsPinned();
        CurrentVel2D += FVector2D(LinVel.X, LinVel.Y) * 0.55f;
        const float BlastProx = FMath::Clamp(1.f - static_cast<float>(FVector::Dist2D(BlastCenter, GetActorLocation())) / FMath::Max(100.f, BlastRadiusUU), 0.f, 1.f);
        const float CoverSupK = UWW3CombatSubsystem::GetCoverSuppressionMultiplier(CurrentCover);
        const float SupAdd = FMath::Max(static_cast<float>(LinVel.Size()) / 350.f, BlastProx * WW3CombatConst::SuppressionExplosionMax) * CoverSupK;
        Suppression = FMath::Min(1.f, Suppression + FMath::Clamp(SupAdd, 0.f, WW3CombatConst::SuppressionExplosionMax));
        if (!bWasPinned && IsPinned() && Team == 0)
        {
            if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
            {
                Aud->PlayBarkByName(FactionKey, TEXT("pinned"), GetActorLocation(), static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 1.0f);
            }
        }
    }
}

void AWW3Entity::SyncCoverStateEnum()
{
    CoverState = WW3CombatConst::ToCombatCoverState(CurrentCover);
}

void AWW3Entity::RefreshCoverStateAndSlots(bool bSnapToCover, const FVector& ArrivalDir2D, float CustomSnapRadiusUU)
{
    if (Def.Category != EWW3Category::Infantry)
    {
        CurrentCover = EWW3CoverLevel::None;
        CoverState = EWW3CombatCoverState::Exposed;
        bHasCoverSnapSlots = false;
        return;
    }
    if (bInGarrison)
    {
        CurrentCover = EWW3CoverLevel::Garrison;
        CoverState = EWW3CombatCoverState::Garrison;
        bHasCoverSnapSlots = false;
        return;
    }
    if (bInDugout)
    {
        CurrentCover = EWW3CoverLevel::Dugout;
        CoverState = EWW3CombatCoverState::Dugout;
        return;
    }

    UWorld* W = GetWorld();
    if (!W) return;

    AWW3Entity* ThreatEnt = AttackTarget.Get();
    FVector ThreatLoc = (ThreatEnt && ThreatEnt->IsAlive()) ? ThreatEnt->GetActorLocation() : FVector::ZeroVector;
    if (bSnapToCover && ThreatLoc.IsNearlyZero())
    {
        if (AWW3Entity* NearestFoe = FindTarget(); NearestFoe && NearestFoe->IsAlive())
        {
            ThreatLoc = NearestFoe->GetActorLocation();
        }
    }

    CurrentCover = FWW3CombatMechanics::EvaluateCoverAtWorld(W, this, GetActorLocation(), ThreatLoc, bInDugout, bInGarrison);
    SyncCoverStateEnum();

    if (!bSnapToCover)
    {
        return;
    }

    FVector ThreatDir2D = ThreatLoc.IsNearlyZero()
        ? ArrivalDir2D.GetSafeNormal2D()
        : (ThreatLoc - GetActorLocation()).GetSafeNormal2D();
    if (ThreatDir2D.IsNearlyZero())
    {
        ThreatDir2D = GetActorForwardVector().GetSafeNormal2D();
    }

    const int32 MemberCount = Def.IsSingleModelInfantry() ? 1 : FMath::Clamp(SquadPivots.Num(), 1, 4);
    const float SnapSearchR = (CustomSnapRadiusUU > 10.f) ? CustomSnapRadiusUU : WW3CombatConst::CoverSnapRadiusUU;
    FWW3CoverSnapResult Snap;
    if (FWW3CombatMechanics::FindSnapCoverSlots(W, this, GetActorLocation(), ThreatDir2D, MemberCount, SnapSearchR, Snap) && Snap.bFoundCover)
    {
        FVector SafeAnchor = Snap.SnapCenter;
        if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
        {
            bool bDummyBridge = false;
            PathSys->ClampPositionToBridgeOrLand(SafeAnchor, VisualRadius * 0.65f, EWW3NavDomain::Infantry, bDummyBridge);
            SafeAnchor.Z = PathSys->SampleTerrainHeightZ(SafeAnchor, true);
        }
        BaseZ = static_cast<float>(SafeAnchor.Z);

        // Smooth sprint-into-cover instead of 1-frame SetActorLocation teleport!
        const FVector FaceDir = (-Snap.SafeNormal).GetSafeNormal2D();
        const float TargetCoverYaw = !FaceDir.IsNearlyZero()
            ? static_cast<float>(FaceDir.Rotation().Yaw)
            : static_cast<float>(GetActorRotation().Yaw);
        if (static_cast<float>(FVector::DistSquared2D(GetActorLocation(), SafeAnchor)) > FMath::Square(14.f))
        {
            bHasPendingCoverSprint = true;
            PendingCoverAnchor = SafeAnchor;
            PendingCoverFaceYaw = TargetCoverYaw;
        }
        else
        {
            bHasPendingCoverSprint = false;
            if (!FaceDir.IsNearlyZero())
            {
                SetActorRotation(FRotator(0.f, TargetCoverYaw, 0.f));
            }
        }

        const FTransform CoverTargetXf(FRotator(0.f, TargetCoverYaw, 0.f), SafeAnchor);
        for (int32 i = 0; i < 4; ++i)
        {
            if (Snap.MemberWorldSlots.IsValidIndex(i))
            {
                const FVector LocalPt = CoverTargetXf.InverseTransformPosition(Snap.MemberWorldSlots[i]);
                CoverSnapLocalOffsets[i] = FVector(LocalPt.X, LocalPt.Y, 0.f);
            }
            else
            {
                CoverSnapLocalOffsets[i] = DefaultSquadOffsets[i];
            }
        }
        bHasCoverSnapSlots = !Def.IsSingleModelInfantry();
        CurrentCover = Snap.Level;
        SyncCoverStateEnum();
    }
    else
    {
        bHasCoverSnapSlots = false;
    }
}

void AWW3Entity::SyncGarrisonVisibility(bool bHiddenInGarrison)
{
    UWorld* W = GetWorld();
    if (bHiddenInGarrison)
    {
        if (InfantryVisualHandles.Num() > 0 && W)
        {
            if (UWW3InfantryVisualSubsystem* InfSys = W->GetSubsystem<UWW3InfantryVisualSubsystem>())
            {
                for (int32 H : InfantryVisualHandles)
                {
                    if (H != INDEX_NONE) InfSys->ReleaseSoldier(H);
                }
            }
            InfantryVisualHandles.Reset();
        }
        for (USceneComponent* Piv : SquadPivots)
        {
            if (Piv) Piv->SetVisibility(false, true);
        }
        if (CoverRing) CoverRing->SetVisibility(false);
        SetActorHiddenInGame(true);
    }
    else
    {
        SetActorHiddenInGame(false);
        for (USceneComponent* Piv : SquadPivots)
        {
            if (Piv) Piv->SetVisibility(true, true);
        }
        const bool bAllowReacquireSkeletal = true;
        if (Def.Category == EWW3Category::Infantry && bAllowReacquireSkeletal
            && UWW3InfantryVisualSubsystem::IsSkeletalInfantryEnabled() && W && InfantryVisualHandles.IsEmpty())
        {
            if (UWW3InfantryVisualSubsystem* InfSys = W->GetSubsystem<UWW3InfantryVisualSubsystem>())
            {
                const float ReacquireScale = (GM && GM->bIsAuthoredMap) ? (IsHeroUnit() ? 0.90f : 0.84f) : 1.0f;
                const bool bIsOfficerLeader = IsHeroUnit();
                const EWW3InfantryRoleWeapon RoleWep = ResolveInfantryRoleWeapon(Def, bIsOfficerLeader);
                for (int32 i = 0; i < SquadPivots.Num(); ++i)
                {
                    const int32 H = SquadPivots[i] ? InfSys->AcquireSoldier(SquadPivots[i], FactionKey, i, ReacquireScale, RoleWep, bIsOfficerLeader) : INDEX_NONE;
                    InfantryVisualHandles.Add(H);
                    if (H != INDEX_NONE && SquadMeshComps.IsValidIndex(i) && SquadMeshComps[i])
                    {
                        SquadMeshComps[i]->SetVisibility(false, false);
                        SquadMeshComps[i]->SetHiddenInGame(true, false);
                    }
                    else if (SquadMeshComps.IsValidIndex(i) && SquadMeshComps[i])
                    {
                        SquadMeshComps[i]->SetVisibility(true, false);
                        SquadMeshComps[i]->SetHiddenInGame(false, false);
                    }
                }
            }
        }
    }
}

bool AWW3Entity::OrderGarrison(AActor* BuildingActor, FString* OutMsg)
{
    if (Def.Category != EWW3Category::Infantry || !IsAlive() || !GM || !IsValid(BuildingActor))
    {
        return false;
    }
    if (BuildingActor->GetClass()->ImplementsInterface(UWW3Garrisonable::StaticClass()))
    {
        if (!IWW3Garrisonable::Execute_CanBeGarrisoned(BuildingActor, Team))
        {
            if (OutMsg) *OutMsg = TEXT("Cannot garrison this building");
            return false;
        }
    }
    int32 Cap = 0;
    if (!FWW3CombatMechanics::IsGarrisonableActor(BuildingActor, &Cap) || Cap <= 0)
    {
        if (OutMsg) *OutMsg = TEXT("Building is not garrisonable");
        return false;
    }

    const float EnterDist = FWW3CombatMechanics::GetActorFootprintRadiusUU(BuildingActor) + VisualRadius + 240.f;
    if (FVector::Dist2D(GetActorLocation(), BuildingActor->GetActorLocation()) <= EnterDist)
    {
        return EnterGarrison(BuildingActor, OutMsg);
    }

    if (bInGarrison) ExitGarrison();
    PendingGarrisonTarget = BuildingActor;
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bEngagingMassTarget = false;
    RepairBuildingTarget.Reset();
    bHasCoverSnapSlots = false;
    bHasMove = true;
    bAttackMove = false;
    AttackTarget = nullptr;
    MoveTarget = ResolvePerimeterApproachPoint(
        BuildingActor->GetActorLocation(),
        FWW3CombatMechanics::GetActorFootprintRadiusUU(BuildingActor));
    bHasLastPursuitTargetPos = false;
    ResetPathProgressTracking();
    RequestPathTo(MoveTarget, false);
    return true;
}

bool AWW3Entity::EnterGarrison(AActor* BuildingActor, FString* OutMsg)
{
    if (Def.Category != EWW3Category::Infantry || !IsAlive() || !GM || !IsValid(BuildingActor))
    {
        return false;
    }
    if (BuildingActor->GetClass()->ImplementsInterface(UWW3Garrisonable::StaticClass()))
    {
        if (!IWW3Garrisonable::Execute_CanBeGarrisoned(BuildingActor, Team))
        {
            if (OutMsg) *OutMsg = TEXT("Cannot garrison this building");
            return false;
        }
    }
    if (bInGarrison && GarrisonedBuilding.Get() == BuildingActor)
    {
        return true;
    }
    if (bInGarrison)
    {
        ExitGarrison();
    }
    if (!GM->RegisterGarrisonOccupant(BuildingActor, this, OutMsg))
    {
        return false;
    }

    if (bInDugout)
    {
        bInDugout = false;
        if (DugoutProp.IsValid()) { DugoutProp->Destroy(); DugoutProp.Reset(); }
    }
    PendingGarrisonTarget.Reset();
    bHasMove = false;
    bHasCoverSnapSlots = false;
    CurrentVel2D = FVector2D::ZeroVector;
    PathWaypoints.Reset();
    PathWaypointIdx = 0;

    GarrisonedBuilding = BuildingActor;
    bInGarrison = true;
    CurrentCover = EWW3CoverLevel::Garrison;
    SyncCoverStateEnum();
    SetActorLocation(BuildingActor->GetActorLocation());
    SyncGarrisonVisibility(true);

    int32 Cap = 0;
    FWW3CombatMechanics::IsGarrisonableActor(BuildingActor, &Cap);
    const int32 OccCount = GM->GetGarrisonOccupantCount(BuildingActor);
    FWW3CombatMechanics::PushCombatWorldText(
        GetWorld(),
        BuildingActor->GetActorLocation() + FVector(0.f, 0.f, WW3CombatConst::GarrisonMuzzleHeightUU + 65.f),
        FString::Printf(TEXT("Garrisoned (%d/%d)"), OccCount, FMath::Max(1, Cap)),
        FLinearColor(0.28f, 0.90f, 0.44f, 1.f),
        1.9f);
    return true;
}

bool AWW3Entity::ExitGarrison(const FVector& ExitLoc)
{
    if (!bInGarrison) return false;
    AActor* OldBld = GarrisonedBuilding.Get();
    const FVector FallbackCenter = OldBld ? OldBld->GetActorLocation() : GetActorLocation();
    const float ExitR = OldBld ? (FWW3CombatMechanics::GetActorFootprintRadiusUU(OldBld) + 170.f) : 220.f;

    if (GM && OldBld)
    {
        GM->UnregisterGarrisonOccupant(OldBld, this);
    }
    GarrisonedBuilding.Reset();
    bInGarrison = false;
    CurrentCover = EWW3CoverLevel::None;
    SyncCoverStateEnum();

    FVector OutPos = ExitLoc.IsNearlyZero()
        ? (FallbackCenter + GetActorForwardVector().GetSafeNormal2D() * ExitR)
        : ExitLoc;
    if (UWorld* W = GetWorld())
    {
        if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
        {
            bool bDummyBridge = false;
            PathSys->ClampPositionToBridgeOrLand(OutPos, VisualRadius * 0.75f, EWW3NavDomain::Infantry, bDummyBridge);
            OutPos.Z = PathSys->SampleTerrainHeightZ(OutPos, true);
        }
    }
    BaseZ = static_cast<float>(OutPos.Z);
    SetActorLocation(OutPos);
    SyncGarrisonVisibility(false);

    FWW3CombatMechanics::PushCombatWorldText(
        GetWorld(),
        OutPos + FVector(0.f, 0.f, VisualHeight + 48.f),
        TEXT("Exited"),
        FLinearColor(0.76f, 0.78f, 0.82f, 1.f),
        1.4f);
    return true;
}

void AWW3Entity::UpdateEngineAudioLoop()
{
    if (bDead || IsBuilding()) return;
    const bool bIsHeli = (Def.Category == EWW3Category::Aircraft && IsHeliAircraft());
    const bool bIsVeh = (Def.Category == EWW3Category::Vehicle);
    if (!bIsVeh && !bIsHeli) return;

    UWorld* W = GetWorld();
    UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr;
    if (!Aud) return;

    const int32 AudEntityId = static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu);
    if (!bEngineLoopAttached)
    {
        bEngineLoopAttached = true;
        EWW3EngineAudioType EngType = EWW3EngineAudioType::Light;
        bool bWithTracks = false;
        if (bIsHeli)
        {
            EngType = EWW3EngineAudioType::Heli;
            bWithTracks = false;
        }
        else
        {
            const bool bHeavyVeh = VehiclePhys.bTrackedNeutralTurn || Def.Armor == TEXT("heavy")
                || Def.Cls == TEXT("tank") || Def.Cls == TEXT("arty") || Def.Cls == TEXT("ifv") || Def.Cls == TEXT("mlrs");
            EngType = bHeavyVeh ? EWW3EngineAudioType::Heavy : EWW3EngineAudioType::Light;
            bWithTracks = VehiclePhys.bTrackedNeutralTurn || Def.Cls == TEXT("dozer");
        }
        Aud->AttachEngineLoop(AudEntityId, Root, EngType, 0.f, bWithTracks);
    }

    const float MaxSpdRef = FMath::Max(120.f, Def.Speed * (GM ? GM->UUPerSimPx : 10.f));
    const float SpeedNorm = FMath::Clamp(static_cast<float>(CurrentVel2D.Size()) / MaxSpdRef, 0.f, 1.f);
    const float LoadNorm = FMath::Max3(SpeedNorm, EngineThrottle * 0.75f, LastNeutralTurnNorm * 0.65f);
    const float NormSpd = bIsHeli
        ? FMath::Clamp((0.45f * HeliRotorRPM) + 0.55f * LoadNorm, 0.15f, 1.f)
        : FMath::Clamp(LoadNorm, 0.f, 1.f);
    Aud->UpdateEngineLoop(AudEntityId, GetActorLocation(), NormSpd, !IsHidden() && IsAlive());
}

void AWW3Entity::DetachEngineAudioLoop()
{
    if (!bEngineLoopAttached) return;
    bEngineLoopAttached = false;
    if (UWorld* W = GetWorld())
    {
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->DetachEngineLoop(static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu));
        }
    }
}

void AWW3Entity::StopDroneBuzzAudio()
{
    if (DroneBuzzAudioComp)
    {
        if (IsValid(DroneBuzzAudioComp))
        {
            DroneBuzzAudioComp->Stop();
            DroneBuzzAudioComp->DestroyComponent();
        }
        DroneBuzzAudioComp = nullptr;
    }
}

void AWW3Entity::StopTurretTraverseAudio()
{
    if (TurretTraverseAudioComp)
    {
        if (IsValid(TurretTraverseAudioComp))
        {
            TurretTraverseAudioComp->Stop();
            TurretTraverseAudioComp->DestroyComponent();
        }
        TurretTraverseAudioComp = nullptr;
    }
}

void AWW3Entity::StopJetEngineAudio()
{
    if (JetEngineAudioComp)
    {
        if (IsValid(JetEngineAudioComp))
        {
            JetEngineAudioComp->Stop();
            JetEngineAudioComp->DestroyComponent();
        }
        JetEngineAudioComp = nullptr;
    }
}

void AWW3Entity::TriggerSiloLaunchSequence(float PreLaunchSec, int32 SalvoCount)
{
    const float LaunchDur = FMath::Max(0.25f, PreLaunchSec) + static_cast<float>(FMath::Max(1, SalvoCount)) * 0.85f + 2.5f;
    SiloLaunchTimer = FMath::Max(SiloLaunchTimer, LaunchDur);
    SiloDoorOpenTarget = 1.0f;
}

void AWW3Entity::UpdateHeliCrashDescent(float Dt)
{
    const float ClampedDt = FMath::Clamp(Dt, 0.001f, 0.05f);
    HeliCrashTimer += ClampedDt;
    HeliCrashVel.Z -= 780.f * ClampedDt;

    FVector Loc = GetActorLocation() + HeliCrashVel * ClampedDt;
    FRotator Rot = GetActorRotation();
    Rot.Yaw = FRotator::NormalizeAxis(static_cast<float>(Rot.Yaw) + 360.f * ClampedDt);
    SetActorRotation(Rot);

    AircraftPitchDeg = FMath::FInterpTo(AircraftPitchDeg, -42.f, ClampedDt, 3.2f);
    BankAngle = FMath::FInterpTo(BankAngle, 52.f, ClampedDt, 3.6f);
    HeliRotorRPM = FMath::Max(0.20f, HeliRotorRPM - ClampedDt * 0.35f);
    if (RotorPivot) RotorPivot->AddLocalRotation(FRotator(0.f, 1680.f * HeliRotorRPM * ClampedDt, 0.f));
    if (TailRotorPivot) TailRotorPivot->AddLocalRotation(FRotator(2400.f * HeliRotorRPM * ClampedDt, 0.f, 0.f));
    if (ModelPivot) ModelPivot->SetRelativeRotation(FRotator(AircraftPitchDeg, 0.f, BankAngle));

    UWorld* W = GetWorld();
    float GroundZ = 0.f;
    if (W)
    {
        if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
        {
            GroundZ = PathSys->SampleTerrainHeightZ(Loc, true);
        }
        HeliCrashSmokeAccum += ClampedDt;
        if (HeliCrashSmokeAccum >= 0.08f)
        {
            HeliCrashSmokeAccum -= 0.08f;
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->SpawnSmokePuff(Loc, 165.f, 2.4f, FLinearColor(0.14f, 0.13f, 0.12f, 0.92f));
                VfxDir->SpawnDustPuff(Loc + FVector(0.f, 0.f, -20.f), 105.f, 0.75f, FLinearColor(1.0f, 0.45f, 0.10f, 0.90f));
            }
        }
    }

    if (static_cast<float>(Loc.Z) <= GroundZ + 45.f || HeliCrashTimer >= 2.8f)
    {
        Loc.Z = GroundZ + 12.f;
        SetActorLocation(Loc);
        if (W)
        {
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->PlayExplosion(EWW3VfxExplosionSize::Large, Loc);
                VfxDir->SpawnWreckFire(Loc, 45.f, 1.15f);
            }
            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
            {
                Aud->PlayExplosion(EWW3ExplosionSize::Large, Loc, 1.0f);
            }
        }
        if (GM)
        {
            GM->SpawnImpactFX(Loc + FVector(0.f, 0.f, 45.f), VisualRadius * 3.0f, FLinearColor(1.f, 0.36f, 0.06f), 1.45f);
            GM->SpawnImpactCrater(Loc, 210.f);
            GM->TriggerCameraShake(Loc, 0.75f);
            if (Body && Body->GetStaticMesh())
            {
                GM->SpawnPhysicsWreckAndDebris(Body->GetStaticMesh(), Loc, GetActorRotation(), Body->GetComponentScale(), VisualRadius, false);
            }
        }
        bHeliCrashing = false;
        SetActorHiddenInGame(true);
        SetLifeSpan(0.1f);
        return;
    }

    SetActorLocation(Loc);
}

bool AWW3Entity::OrderDigIn()
{
    if (Def.Category != EWW3Category::Infantry || !IsAlive() || bInDugout) return false;
    bHasMove = false;
    bInDugout = true;
    CurrentCover = EWW3CoverLevel::Dugout;

    if (UWorld* W = GetWorld(); W && GM && !DugoutProp.IsValid())
    {
        FActorSpawnParameters P;
        P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        if (AWW3CoverPropActor* Prop = W->SpawnActor<AWW3CoverPropActor>(AWW3CoverPropActor::StaticClass(), GetActorLocation(), GetActorRotation(), P))
        {
            UStaticMesh* SB = GM->ResolveMesh(TEXT("/Game/Assets/BakedModels/sandbag/sandbag/StaticMeshes/sandbag"), NAME_None);
            Prop->OwnerTeam = Team;
            Prop->InitCoverProp(EWW3CoverLevel::Dugout, SB, nullptr, FVector(1.75f), 480.f);
            DugoutProp = Prop;
            GM->CoverProps.Add(Prop);
        }
    }
    return true;
}

void AWW3Entity::Tick(float Dt)
{
    Super::Tick(Dt);
    if (bDead)
    {
        if (bSquadDeathCollapsing)
        {
            UpdateDeathCollapse(Dt);
        }
        else if (bHeliCrashing)
        {
            UpdateHeliCrashDescent(Dt);
        }
        return;
    }
    if (!IsAlive() || !GM) return;

    // Cinematic Test Lab Stage Freeze: hold units in place so user can position & order BOTH armies cleanly!
    if (GM->MatchMode == EWW3MatchMode::TestRange && GM->bTestRangeStageFreeze)
    {
        return;
    }

    // Cycle 9 CoH3 / Zero Hour Commander Aura Ring gentle rotation (18 deg/s, zero-GC & headless guarded)
    if (LeaderAuraRing && FApp::CanEverRender())
    {
        LeaderAuraYawDeg = FMath::Fmod(LeaderAuraYawDeg + Dt * 18.f, 360.f);
        LeaderAuraRing->SetRelativeRotation(FRotator(0.f, LeaderAuraYawDeg, 0.f));
    }

    if (EWDisabledTimer > 0.f)
    {
        EWDisabledTimer = FMath::Max(0.f, EWDisabledTimer - Dt);
    }
    if (DisabledTimer > 0.f)
    {
        DisabledTimer = FMath::Max(0.f, DisabledTimer - Dt);
        return;
    }
    if (StealthRevealTimer > 0.f) StealthRevealTimer = FMath::Max(0.f, StealthRevealTimer - Dt);
    if (SpecialCooldown > 0.f) SpecialCooldown = FMath::Max(0.f, SpecialCooldown - Dt);
    if (Def.bAircraftCarrier && AirWingPips < 4)
    {
        AirWingRegenTimer += Dt;
        if (AirWingRegenTimer >= 18.f)
        {
            AirWingRegenTimer = 0.f;
            AirWingPips = FMath::Min(4, AirWingPips + 1);
        }
    }

    UpdateSquadAndPostureVisuals(Dt);

    if (IsBuilding())
    {
        if (bIsSelling)
        {
            SellTimer -= Dt;
            ModelPivot->SetRelativeScale3D(FVector(1.f, 1.f, FMath::Clamp(SellTimer / 3.0f, 0.10f, 1.f)));
            if (SellTimer <= 0.f)
            {
                const FWW3FactionDef* F = GM->GetTeamFaction(Team);
                if (FWW3TeamState* T = GM->GetTeam(Team); T && F)
                {
                    const float Refund = Def.CostFunds * F->CostMod * 0.50f;
                    T->Funds += Refund;
                    GM->PushFloatingCombatText(FString::Printf(TEXT("+$%.0f SOLD"), Refund), GetActorLocation() + FVector(0, 0, VisualHeight), FLinearColor(0.32f, 0.96f, 0.48f, 1.f), 2.f);
                }
                Die(nullptr);
            }
            return;
        }
        if (!bConstructed) { TickConstruction(Dt); return; }

        // Wave 5 Track 3: Animated Strategic Missile Silo twin blast doors + 4 Hz warning strobe + pressurized shaft venting!
        if (SiloDoorLComp || SiloDoorRComp || SiloWarningLight)
        {
            if (SiloLaunchTimer > 0.f)
            {
                SiloLaunchTimer = FMath::Max(0.f, SiloLaunchTimer - Dt);
            }
            SiloDoorOpenTarget = (SiloLaunchTimer > 0.f) ? 1.f : 0.f;
            const float DoorRate = (SiloDoorOpenTarget > SiloDoorOpenAlpha) ? (1.0f / 0.95f) : 0.45f;
            SiloDoorOpenAlpha = FMath::FInterpConstantTo(SiloDoorOpenAlpha, SiloDoorOpenTarget, Dt, DoorRate);

            if (SiloDoorLComp)
            {
                SiloDoorLComp->SetRelativeLocation(FVector(0.f, -260.f * SiloDoorOpenAlpha, 0.f));
            }
            if (SiloDoorRComp)
            {
                SiloDoorRComp->SetRelativeLocation(FVector(0.f, 260.f * SiloDoorOpenAlpha, 0.f));
            }

            if (SiloLaunchTimer > 0.f)
            {
                if (SiloWarningLight)
                {
                    SiloWarningPhase += Dt * 4.0f * 2.0f * PI;
                    const float Pulse01 = 0.5f + 0.5f * FMath::Sin(SiloWarningPhase);
                    SiloWarningLight->SetIntensity(18000.f * Pulse01);
                }
                SiloSteamAccum += Dt;
                if (SiloSteamAccum >= 0.25f)
                {
                    SiloSteamAccum -= 0.25f;
                    if (UWorld* SiloW = GetWorld())
                    {
                        if (UWW3VfxDirector* VfxDir = SiloW->GetSubsystem<UWW3VfxDirector>())
                        {
                            const FVector ShaftBase = GetActorLocation() + FVector(0.f, 0.f, 95.f);
                            const FLinearColor SteamTint(0.94f, 0.96f, 0.99f, 0.85f);
                            VfxDir->SpawnDustPuff(
                                ShaftBase + FVector(FMath::FRandRange(-95.f, 95.f), FMath::FRandRange(-95.f, 95.f), 0.f),
                                210.f, 2.2f, SteamTint);
                            VfxDir->SpawnDustPuff(
                                ShaftBase + FVector(FMath::FRandRange(-65.f, 65.f), FMath::FRandRange(-65.f, 65.f), 45.f),
                                175.f, 1.85f, SteamTint);
                        }
                    }
                }
            }
            else
            {
                if (SiloWarningLight)
                {
                    SiloWarningLight->SetIntensity(0.f);
                }
                SiloSteamAccum = 0.f;
                SiloWarningPhase = 0.f;
            }
        }
        // Wave 6: Continuous 360-degree radar dish sweep on RadarSite_HD buildings & counter-battery radars!
        if (bSpinningRadarTurret && bHasIndependentTurret && TurretPivot)
        {
            TurretYawDeg = FRotator::NormalizeAxis(TurretYawDeg + 56.f * Dt);
            TurretPivot->SetRelativeRotation(FRotator(0.f, TurretYawDeg, 0.f));
        }
        if (bIsRepairing && Health < MaxHealth)
        {
            if (FWW3TeamState* T = GM->GetTeam(Team))
            {
                const float CostPerSec = FMath::Max(4.f, Def.CostFunds * 0.25f / 40.f);
                if (T->Funds >= CostPerSec * Dt)
                {
                    T->Funds -= CostPerSec * Dt;
                    Health = FMath::Min(MaxHealth, Health + (MaxHealth / 40.f) * Dt);
                    if (Health >= MaxHealth - 1.f) bIsRepairing = false;
                }
                else
                {
                    bIsRepairing = false;
                }
            }
        }
        if (!bPoweredOffline || (Def.Key != TEXT("airfield") && Def.Key != TEXT("uplink")))
        {
            TickProduction(Dt);
        }
        if (Def.Weapon.Damage > 0.f && !bPoweredOffline && EWDisabledTimer <= 0.f)
        {
            TickCombat(Dt);
        }
        return;
    }

    if (SmokeCooldown > 0.f) SmokeCooldown = FMath::Max(0.f, SmokeCooldown - Dt);
    if (ShootScootReverseTimer > 0.f) ShootScootReverseTimer = FMath::Max(0.f, ShootScootReverseTimer - Dt);
    if (ApsCooldownTimer > 0.f) ApsCooldownTimer = FMath::Max(0.f, ApsCooldownTimer - Dt);
    if (DeflectedTextCooldown > 0.f) DeflectedTextCooldown = FMath::Max(0.f, DeflectedTextCooldown - Dt);
    if (TankSpottedBarkCooldown > 0.f) TankSpottedBarkCooldown = FMath::Max(0.f, TankSpottedBarkCooldown - Dt);
    if (DriverStunTimer > 0.f) DriverStunTimer = FMath::Max(0.f, DriverStunTimer - Dt);
    if (AbandonGraceTimer > 0.f) AbandonGraceTimer = FMath::Max(0.f, AbandonGraceTimer - Dt);
    if (AutoCoverSeekCooldown > 0.f) AutoCoverSeekCooldown = FMath::Max(0.f, AutoCoverSeekCooldown - Dt);
    if (StandoffKiteCooldown > 0.f) StandoffKiteCooldown = FMath::Max(0.f, StandoffKiteCooldown - Dt);
    if (DroneCarrierWaveCooldown > 0.f) DroneCarrierWaveCooldown = FMath::Max(0.f, DroneCarrierWaveCooldown - Dt);
    if (FPVLaunchCooldown > 0.f) FPVLaunchCooldown = FMath::Max(0.f, FPVLaunchCooldown - Dt);
    if (GrenadeThrowCooldown > 0.f) GrenadeThrowCooldown = FMath::Max(0.f, GrenadeThrowCooldown - Dt);
    if (HackerStunCooldown > 0.f) HackerStunCooldown = FMath::Max(0.f, HackerStunCooldown - Dt);
    if (EWJammedTimer > 0.f) EWJammedTimer = FMath::Max(0.f, EWJammedTimer - Dt);
    if (SpottedAccuracyBuffTimer > 0.f) SpottedAccuracyBuffTimer = FMath::Max(0.f, SpottedAccuracyBuffTimer - Dt);
    if (CommissarAuraTimer > 0.f) CommissarAuraTimer = FMath::Max(0.f, CommissarAuraTimer - Dt);
    if (OfficerAuraTimer > 0.f) OfficerAuraTimer = FMath::Max(0.f, OfficerAuraTimer - Dt);
    if (RaidLeadAuraTimer > 0.f) RaidLeadAuraTimer = FMath::Max(0.f, RaidLeadAuraTimer - Dt);
    if (EWEmpAutoCooldown > 0.f) EWEmpAutoCooldown = FMath::Max(0.f, EWEmpAutoCooldown - Dt);
    if (LastDamageSourceTimer > 0.f) LastDamageSourceTimer = FMath::Max(0.f, LastDamageSourceTimer - Dt);

    // Continuous 360-degree radar dish sweep for mobile CBR / radar vehicles too (no longer gated inside IsBuilding()!)
    if (bSpinningRadarTurret && bHasIndependentTurret && TurretPivot)
    {
        TurretYawDeg = FRotator::NormalizeAxis(TurretYawDeg + 64.f * Dt);
        TurretPivot->SetRelativeRotation(FRotator(0.f, TurretYawDeg, 0.f));
    }

    if (bAbandoned)
    {
        TickAbandonedReCrew(Dt);
        return;
    }

    if (bInGarrison)
    {
        AActor* Bld = GarrisonedBuilding.Get();
        const AWW3Entity* BldEnt = Cast<AWW3Entity>(Bld);
        if (!IsValid(Bld) || (BldEnt && !BldEnt->IsAlive()))
        {
            ExitGarrison();
        }
    }
    else if (PendingGarrisonTarget.IsValid())
    {
        AActor* TargetBld = PendingGarrisonTarget.Get();
        const AWW3Entity* BldEnt = Cast<AWW3Entity>(TargetBld);
        if (!IsValid(TargetBld) || (BldEnt && !BldEnt->IsAlive()))
        {
            PendingGarrisonTarget.Reset();
            bHasMove = false;
        }
        else
        {
            const float EnterDist = FWW3CombatMechanics::GetActorFootprintRadiusUU(TargetBld) + VisualRadius + 240.f;
            if (FVector::Dist2D(GetActorLocation(), TargetBld->GetActorLocation()) <= EnterDist)
            {
                if (!EnterGarrison(TargetBld))
                {
                    PendingGarrisonTarget.Reset();
                    bHasMove = false;
                }
            }
        }
    }

    // Cycle 8 EW Vehicle periodic cyan electronic warfare sweep pulse (zero-GC, guarded by ActiveFXCount < 36)
    if (bIsEWVehicleUnit && GM && FApp::CanEverRender())
    {
        EwPulseTimer -= Dt;
        if (EwPulseTimer <= 0.f)
        {
            EwPulseTimer = 3.2f;
            if (GM->ActiveFXCount < 36)
            {
                if (UWorld* W = GetWorld())
                {
                    const FVector PulsePos = GetActorLocation() + FVector(0.f, 0.f, VisualHeight * 0.85f);
                    AWW3FXActor::SpawnDustPuff(W, PulsePos, FLinearColor(0.16f, 0.88f, 1.0f, 0.48f), 1.45f, 0.95f);
                }
            }
        }
    }

    // Clear finished build site reference cleanly so Dozer returns to idle
    if (BuildSite.IsValid() && (!BuildSite->IsAlive() || BuildSite->bConstructed))
    {
        BuildSite = nullptr;
    }

    // Dozer active structural repair on damaged friendly buildings
    if (RepairBuildingTarget.IsValid())
    {
        AWW3Entity* RepBld = RepairBuildingTarget.Get();
        if (!RepBld || !RepBld->IsAlive() || RepBld->Health >= RepBld->MaxHealth - 0.5f)
        {
            if (RepBld && RepBld->Health >= RepBld->MaxHealth - 0.5f)
            {
                RepBld->Health = RepBld->MaxHealth;
                RepBld->bIsRepairing = false;
            }
            RepairBuildingTarget.Reset();
        }
        else if (Def.Cls == TEXT("dozer"))
        {
            const float RepairReach = RepBld->GetSelectRadius() + VisualRadius + 460.f;
            const float DistToBld = static_cast<float>(FVector::Dist2D(GetActorLocation(), RepBld->GetActorLocation()));
            if (DistToBld <= RepairReach)
            {
                bHasMove = false;
                RepBld->bIsRepairing = true;
                const float DozerHeal = (RepBld->MaxHealth / 25.f) * Dt;
                RepBld->Health = FMath::Min(RepBld->MaxHealth, RepBld->Health + DozerHeal);
                SmokeTimer -= Dt;
                if (SmokeTimer <= 0.f)
                {
                    SmokeTimer = 0.75f;
                    const FVector SparkPos = RepBld->GetActorLocation() + FVector(FMath::FRandRange(-140.f, 140.f), FMath::FRandRange(-140.f, 140.f), 55.f);
                    if (UWW3VfxDirector* VfxDir = GetWorld() ? GetWorld()->GetSubsystem<UWW3VfxDirector>() : nullptr)
                    {
                        VfxDir->SpawnDustPuff(SparkPos, RepBld->GetSelectRadius() * 0.35f, 0.9f, GM->GetBiomeDustTint());
                    }
                }
                if (RepBld->Health >= RepBld->MaxHealth - 0.5f)
                {
                    RepBld->Health = RepBld->MaxHealth;
                    RepBld->bIsRepairing = false;
                    RepairBuildingTarget.Reset();
                }
            }
        }
    }

    // C&C Generals Guard: follow escorted unit, enforce guard leash return, and return to guard anchor when threats clear
    if (bGuardOrder)
    {
        const float GuardLeashR = FMath::Max(RangeUU() * 2.0f, (IsJetAircraft() || Def.Weapon.AntiAir > 0) ? 4800.f : 2800.f);
        if (GuardFollowTarget.IsValid())
        {
            AWW3Entity* FollowEnt = GuardFollowTarget.Get();
            if (FollowEnt && FollowEnt->IsAlive())
            {
                const FVector FollowLoc = FollowEnt->GetActorLocation();
                GuardAnchor = FVector(FollowLoc.X, FollowLoc.Y, BaseZ);
                if (IsDroneAircraft() || IsJetAircraft())
                {
                    DroneOrbitCenter = FVector2D(FollowLoc.X, FollowLoc.Y);
                    bHasDroneOrbitCenter = true;
                }
            }
            else
            {
                GuardFollowTarget.Reset();
            }
        }

        const FVector MyLoc = GetActorLocation();
        const float DistFromAnchor = static_cast<float>(FVector::Dist2D(MyLoc, GuardAnchor));
        if (AttackTarget.IsValid())
        {
            AWW3Entity* AtkT = AttackTarget.Get();
            const float TargetDistFromAnchor = (AtkT && AtkT->IsAlive())
                ? static_cast<float>(FVector::Dist2D(AtkT->GetActorLocation(), GuardAnchor))
                : 0.f;
            if (DistFromAnchor > GuardLeashR && TargetDistFromAnchor > GuardLeashR + RangeUU() * 0.5f)
            {
                AttackTarget = nullptr;
                bExplicitAttackOrder = false;
                MoveTarget = GuardAnchor;
                bHasMove = true;
                bAttackMove = true;
                RequestPathTo(MoveTarget, false);
            }
        }
        else
        {
            if (GuardFollowTarget.IsValid())
            {
                if (DistFromAnchor > 480.f)
                {
                    const float MoveTargetDistFromAnchor = static_cast<float>(FVector::Dist2D(MoveTarget, GuardAnchor));
                    if (!bHasMove || MoveTargetDistFromAnchor > 360.f)
                    {
                        const uint32 SeedId = (UniqueEntityId != 0u) ? UniqueEntityId : GetUniqueID();
                        const float EscortAngle = static_cast<float>(SeedId % 12u) * 0.523599f;
                        const float EscortDist = GuardFollowTarget->GetSelectRadius() + VisualRadius + 240.f;
                        MoveTarget = FVector(
                            GuardAnchor.X + FMath::Cos(EscortAngle) * EscortDist,
                            GuardAnchor.Y + FMath::Sin(EscortAngle) * EscortDist,
                            BaseZ);
                        bHasMove = true;
                        bAttackMove = true;
                        RequestPathTo(MoveTarget, false);
                    }
                }
            }
            else if (!bHasMove && DistFromAnchor > 550.f)
            {
                MoveTarget = GuardAnchor;
                bHasMove = true;
                bAttackMove = true;
                RequestPathTo(MoveTarget, false);
            }
        }
    }

    TickMoraleAndSupply(Dt);
    TickSupportAurasAndSpecialRoles(Dt);
    if (bDead || !IsAlive()) return;
    if (Def.Cls == TEXT("harv"))
    {
        const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
        if ((Spec && Spec->Economy.bHarvestersEnabledInBattle) || GM->MatchMode == EWW3MatchMode::Tutorial || JobPhase > 0)
        {
            TickHarvester(Dt);
        }
    }
    if (PendingSalvoCount > 0)
    {
        TickPendingSalvo(Dt);
    }
    TickCombat(Dt);
    if (bDead || !IsAlive()) return;
    TickMovement(Dt);
}

void AWW3Entity::TickConstruction(float Dt)
{
    bool bDozerNear = false;
    const FVector MyLoc = GetActorLocation();
    const float CheckR = VisualRadius + 620.f;
    const float CheckR2 = CheckR * CheckR;
    const FWW3SpatialHashGrid& Grid = GM->GetEntitySpatialGrid();
    const TArray<FWW3EntitySpatialEntry>& Entries = GM->GetEntitySpatialEntries();
    static const FName DozerCls(TEXT("dozer"));
    Grid.QueryRadius(static_cast<float>(MyLoc.X), static_cast<float>(MyLoc.Y), CheckR, [&](int32 EntryIdx) -> bool
    {
        const FWW3EntitySpatialEntry& Entry = Entries[EntryIdx];
        if (Entry.Team != Team || Entry.Cls != DozerCls) return true;
        const float DX = Entry.Pos.X - static_cast<float>(MyLoc.X);
        const float DY = Entry.Pos.Y - static_cast<float>(MyLoc.Y);
        if (DX * DX + DY * DY < CheckR2)
        {
            if (AWW3Entity* E = Entry.Entity.Get(); E && E->IsAlive())
            {
                bDozerNear = true;
                return false;
            }
        }
        return true;
    });

    const FWW3TeamState* TS = GM->GetTeamConst(Team);
    const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
    const float SurgeMult = (TS && TS->SurgeProdTimer > 0.f) ? 2.0f : ((TS && TS->SurgeRetoolTimer > 0.f) ? 0.0f : 1.0f);
    const float GodMult = (GM->MatchMode == EWW3MatchMode::TestRange && Team == 0)
        ? (GM->bGodInstBuild ? 100.f : (Spec ? Spec->TestRange.BuildSpeedMult : 6.f))
        : 1.f;
    const float Rate = (1.f / FMath::Max(1.f, Def.BuildTimeSec)) * (bDozerNear ? 1.85f : 0.45f) * SurgeMult * GodMult;
    const float Before = BuildProgress;
    BuildProgress = FMath::Min(1.f, BuildProgress + Rate * Dt);
    Health = FMath::Min(MaxHealth, Health + (BuildProgress - Before) * MaxHealth * 0.9f);
    ModelPivot->SetRelativeScale3D(FVector(1.f, 1.f, FMath::Lerp(0.14f, 1.f, BuildProgress)));

    SmokeTimer -= Dt;
    if (SmokeTimer <= 0.f)
    {
        SmokeTimer = 0.65f;
        const FVector DustPos = GetActorLocation() + FVector(FMath::FRandRange(-180.f, 180.f), FMath::FRandRange(-180.f, 180.f), 35.f);
        if (UWW3VfxDirector* VfxDir = GetWorld() ? GetWorld()->GetSubsystem<UWW3VfxDirector>() : nullptr)
        {
            VfxDir->SpawnDustPuff(DustPos, VisualRadius * 0.48f, 1.15f, GM->GetBiomeDustTint());
        }
        else if (UWW3VFXSubsystem* VfxSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3VFXSubsystem>() : nullptr; VfxSys && VfxSys->GetLoadedSystemCount() > 0)
        {
            VfxSys->SpawnVehicleDust(DustPos, 0.85f);
        }
        else
        {
            GM->SpawnDustPuff(DustPos, VisualRadius * 0.45f, 1.1f);
        }
    }

    if (BuildProgress >= 1.f)
    {
        bConstructed = true;
        ModelPivot->SetRelativeScale3D(FVector::OneVector);
        if (Team == 0)
        {
            GM->PushTacticalAlert(TEXT("CONSTRUCTION COMPLETE"), Def.Name, GetActorLocation(), FLinearColor(0.28f, 0.92f, 0.48f, 1.f));
            if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
            {
                Aud->PlayBarkByName(FactionKey, TEXT("build_ready"), GetActorLocation(), static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.90f);
                Aud->PlayUISFX(TEXT("confirm"), 0.55f);
            }
        }
    }
}

void AWW3Entity::TickProduction(float Dt)
{
    if (Queue.Num() == 0) return;
    if (bPoweredOffline && (Def.Key == TEXT("airfield") || Def.Key == TEXT("uplink"))) return;
    const FWW3TeamState* T = GM->GetTeamConst(Team);
    const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
    // P1 Parity: low power disables radar/turrets/airfield/uplink only; it does NOT slow production!
    float Speed = 1.f;
    if (T && T->SurgeProdTimer > 0.f) Speed *= 2.0f;
    else if (T && T->SurgeRetoolTimer > 0.f) Speed = 0.f; // Full 20s retool pause after Surge Production!
    if (T && T->PermanentPlan == EWW3BattlePlan::TotalMobilization) Speed *= 1.25f;
    if (T)
    {
        const FWW3FactionDef* Fac = GM->GetTeamFaction(Team);
        const FWW3EntityDef* QDef = Fac ? Fac->Units.Find(Queue[0].UnitKey) : nullptr;
        if (QDef)
        {
            if (QDef->Category == EWW3Category::Infantry)      Speed *= FMath::Max(0.25f, T->ActiveMods.InfantryTrainSpeedMult);
            else if (QDef->Category == EWW3Category::Vehicle)  Speed *= FMath::Max(0.25f, T->ActiveMods.VehicleTrainSpeedMult);
        }
    }
    FWW3ProductionItem& Item = Queue[0];
    if (GM->MatchMode == EWW3MatchMode::TestRange && Team == 0)
    {
        if (GM->bGodInstBuild)
        {
            Item.Remaining = 0.f;
        }
        else
        {
            Speed *= Spec ? Spec->TestRange.BuildSpeedMult : 6.f;
            Item.Remaining -= Dt * Speed;
        }
    }
    else
    {
        Item.Remaining -= Dt * Speed;
    }
    if (Item.Remaining <= 0.f)
    {
        const FName Key = Item.UnitKey;
        Queue.RemoveAt(0);
        GM->OnProductionComplete(this, Key);
    }
}

void AWW3Entity::TickHarvester(float Dt)
{
    if (!GM || !IsAlive() || IsBuilding()) return;
    UWorld* W = GetWorld();
    const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    const float GatherSec = Spec ? Spec->Economy.HarvGatherSec : 3.f;
    const float BaseLoad = Spec ? Spec->Economy.HarvBaseLoad : 160.f;

    auto FindNearestDepot = [&]() -> AWW3Entity*
    {
        AWW3Entity* BestDepot = nullptr;
        float BestD2 = TNumericLimits<float>::Max();
        const FVector MyLoc = GetActorLocation();
        for (AWW3Entity* E : GM->Entities)
        {
            if (!IsValid(E) || !E->IsAlive() || !E->IsBuilding() || !E->bConstructed || E->Team != Team) continue;
            if (E->Def.Key != TEXT("depot") && E->Def.Key != TEXT("supply") && E->Def.Key != TEXT("hq")) continue;
            const float D2 = FVector::DistSquared2D(MyLoc, E->GetActorLocation());
            if (D2 < BestD2)
            {
                BestD2 = D2;
                BestDepot = E;
            }
        }
        return BestDepot;
    };

    if (JobPhase == 0)
    {
        // 0 = FindField: prefer nearest resource capturable (OilDerrick/Quarry/Mine), else offset from HQ toward center
        FVector BestField = FVector::ZeroVector;
        EWW3CapturableKind BestCapKind = EWW3CapturableKind::OilDerrick;
        bool bFoundField = false;
        if (Terr)
        {
            float BestD2 = FMath::Square(14000.f);
            const FVector MyLoc = GetActorLocation();
            for (const FWW3CapturableRecord& Cap : Terr->GetCapturables())
            {
                if (Cap.bDestroyed) continue;
                if (Cap.Kind != EWW3CapturableKind::OilDerrick && Cap.Kind != EWW3CapturableKind::Quarry && Cap.Kind != EWW3CapturableKind::Mine) continue;
                const float D2 = static_cast<float>(FVector::DistSquared2D(MyLoc, Cap.Location));
                if (D2 < BestD2)
                {
                    BestD2 = D2;
                    BestField = Cap.Location;
                    BestCapKind = Cap.Kind;
                    bFoundField = true;
                }
            }
        }
        if (!bFoundField)
        {
            AWW3Entity* HQ = GM->FindHQ(Team);
            const FVector BaseLoc = HQ ? HQ->GetActorLocation() : GetActorLocation();
            FVector ToCenter = (-BaseLoc).GetSafeNormal2D();
            if (ToCenter.IsNearlyZero()) ToCenter = FVector(1.f, 0.f, 0.f);
            BestField = BaseLoc + ToCenter * 2200.f;
            BestField.Z = BaseZ;
        }
        HarvFieldLoc = BestField;
        const FVector FieldApproach = bFoundField
            ? ResolvePerimeterApproachPoint(HarvFieldLoc, FWW3ScaleTable::ResolveCapturableSizeCm(BestCapKind) * 0.52f)
            : HarvFieldLoc;
        ExecuteMoveInternal(FieldApproach, false, true);
        JobPhase = 1;
    }
    else if (JobPhase == 1)
    {
        // 1 = MoveToField
        if (static_cast<float>(FVector::Dist2D(GetActorLocation(), HarvFieldLoc)) <= 640.f)
        {
            OrderStop();
            HarvTimer = GatherSec;
            JobPhase = 2;
        }
        else if (!bHasMove)
        {
            ExecuteMoveInternal(ResolvePerimeterApproachPoint(HarvFieldLoc, 540.f), false, true);
        }
    }
    else if (JobPhase == 2)
    {
        // 2 = Gather (3s)
        HarvTimer -= Dt;
        if (HarvTimer <= 0.f)
        {
            AWW3Entity* Depot = FindNearestDepot();
            HarvDepot = Depot;
            if (Depot)
            {
                ExecuteMoveInternal(ResolvePerimeterApproachPoint(Depot->GetActorLocation(), Depot->VisualRadius), false, true);
            }
            JobPhase = 3;
        }
    }
    else if (JobPhase == 3)
    {
        // 3 = ReturnToDepot
        AWW3Entity* Depot = HarvDepot.Get();
        if (!IsValid(Depot) || !Depot->IsAlive())
        {
            Depot = FindNearestDepot();
            HarvDepot = Depot;
            if (!Depot) { JobPhase = 0; return; }
            ExecuteMoveInternal(ResolvePerimeterApproachPoint(Depot->GetActorLocation(), Depot->VisualRadius), false, true);
        }
        const float UnloadDist = Depot->GetSelectRadius() + VisualRadius + 320.f;
        if (static_cast<float>(FVector::Dist2D(GetActorLocation(), Depot->GetActorLocation())) <= UnloadDist)
        {
            OrderStop();
            JobPhase = 4;
        }
        else if (!bHasMove)
        {
            ExecuteMoveInternal(ResolvePerimeterApproachPoint(Depot->GetActorLocation(), Depot->VisualRadius), false, true);
        }
    }
    else
    {
        // 4 = Unload (160 * CutMult)
        AWW3Entity* Depot = HarvDepot.Get();
        const FVector DepotLoc = IsValid(Depot) ? Depot->GetActorLocation() : GetActorLocation();
        const float CutMult = Terr ? Terr->GetSupplyCutIncomeMult(Team, DepotLoc) : 1.f;
        const float LoadFunds = BaseLoad * CutMult;
        if (FWW3TeamState* T = GM->GetTeam(Team))
        {
            T->Funds += LoadFunds;
        }
        if (Team == 0)
        {
            GM->PushFloatingCombatText(FString::Printf(TEXT("+$%.0f"), LoadFunds), GetActorLocation() + FVector(0.f, 0.f, VisualHeight + 60.f), FLinearColor(0.32f, 0.96f, 0.48f, 1.f), 1.4f);
        }
        JobPhase = 0;
    }
}

void AWW3Entity::TickAbandonedReCrew(float Dt)
{
    if (!GM || !bAbandoned || !IsAlive()) return;
    TArray<AWW3Entity*> Nearby;
    GM->QueryEntitiesInRadius(GetActorLocation(), 420.f, Nearby);

    int32 CapTeam = -1;
    bool bContested = false;
    for (AWW3Entity* E : Nearby)
    {
        if (!IsValid(E) || E == this || !E->IsAlive() || E->bAbandoned || E->IsRouting()) continue;
        if (E->Def.Category != EWW3Category::Infantry) continue;
        if (CapTeam < 0)
        {
            CapTeam = E->Team;
        }
        else if (CapTeam != E->Team)
        {
            bContested = true;
            break;
        }
    }

    if (bContested)
    {
        return;
    }
    if (CapTeam < 0)
    {
        ReCrewProgress = FMath::Max(0.f, ReCrewProgress - Dt * 0.5f);
        if (ReCrewProgress <= 0.f) ReCrewTeam = -1;
        return;
    }

    if (ReCrewTeam != CapTeam)
    {
        ReCrewTeam = CapTeam;
        ReCrewProgress = 0.f;
    }
    const float NeedSec = (CapTeam == Team) ? WW3CombatRules::ReCrewFriendlySec : WW3CombatRules::ReCrewEnemySec;
    ReCrewProgress += Dt;
    if (ReCrewProgress >= NeedSec)
    {
        const bool bWasEnemy = (CapTeam != Team);
        if (bWasEnemy)
        {
            ConvertToTeam(CapTeam);
        }
        bAbandoned = false;
        ReCrewProgress = 0.f;
        ReCrewTeam = -1;
        AbandonGraceTimer = WW3CombatRules::ReCrewGraceSec;
        Health = FMath::Max(Health, MaxHealth * 0.25f);
        Morale = FMath::Max(Morale, 60.f);
        GM->PushFloatingCombatText(
            bWasEnemy ? TEXT("HULL CAPTURED & RE-CREWED!") : TEXT("VEHICLE RE-CREWED!"),
            GetActorLocation() + FVector(0.f, 0.f, VisualHeight + 80.f),
            FLinearColor(0.28f, 0.96f, 0.52f, 1.f),
            2.2f);
    }
}

void AWW3Entity::TickMoraleAndSupply(float Dt)
{
    UWorld* W = GetWorld();
    const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
    const FWW3FactionDef* F = GM->GetFaction(FactionKey);
    const EWW3MoraleDoctrine Doctrine = F ? UWW3MoraleSubsystem::ResolveDoctrine(F->Morale.Key) : EWW3MoraleDoctrine::Professional;
    const FWW3TeamState* TS = GM->GetTeamConst(Team);

    if (UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr)
    {
        const FVector MyLoc = GetActorLocation();
        bInSupplyArea = (GM->MatchMode == EWW3MatchMode::TestRange) || Terr->IsInSupplyArea(Team, MyLoc);
        if (bInSupplyArea && MaxAmmo > 0.f && Ammo < MaxAmmo)
        {
            bool bNearHQOrAirfield = false;
            bool bNearDepot = false;
            const float SupR = UWW3TerritorySubsystem::BuildingSupplyRadiusUU;
            const float SupR2 = SupR * SupR;
            const float TruckR2 = FMath::Square(UWW3TerritorySubsystem::SupplyTruckRadiusUU);
            const FWW3SpatialHashGrid& Grid = GM->GetEntitySpatialGrid();
            const TArray<FWW3EntitySpatialEntry>& Entries = GM->GetEntitySpatialEntries();
            Grid.QueryRadius(static_cast<float>(MyLoc.X), static_cast<float>(MyLoc.Y), SupR, [&](int32 EntryIdx) -> bool
            {
                const FWW3EntitySpatialEntry& Entry = Entries[EntryIdx];
                if (Entry.Team != Team) return true;
                const float DX = Entry.Pos.X - static_cast<float>(MyLoc.X);
                const float DY = Entry.Pos.Y - static_cast<float>(MyLoc.Y);
                const float D2 = DX * DX + DY * DY;
                if (D2 > SupR2) return true;
                if (AWW3Entity* E = Entry.Entity.Get(); E && E->IsAlive())
                {
                    if (E->IsBuilding() && E->bConstructed)
                    {
                        if (E->Def.Key == TEXT("hq") || E->Def.Key == TEXT("airfield"))
                        {
                            bNearHQOrAirfield = true;
                            return false;
                        }
                        if (E->Def.Key == TEXT("depot") || E->Def.Key == TEXT("supply"))
                        {
                            bNearDepot = true;
                        }
                    }
                    else if (!E->IsBuilding() && E->Def.Cls == TEXT("ammot") && D2 <= TruckR2)
                    {
                        bNearDepot = true;
                    }
                }
                return true;
            });

            float RefillRate = Terr->GetAmmoRefillRatePerSec(Team, MyLoc, bNearHQOrAirfield, bNearDepot);
            if (RefillRate <= 0.f && GM->MatchMode == EWW3MatchMode::TestRange)
            {
                RefillRate = UWW3TerritorySubsystem::AmmoRefillHQOrSuppliedDepotPerSec;
            }
            const float AirRearmMult = (Def.Category == EWW3Category::Aircraft && TS) ? FMath::Max(1.f, TS->ActiveMods.AirRearmSpeedMult) : 1.f;
            if (RefillRate > 0.f)
            {
                Ammo = FMath::Min(MaxAmmo, Ammo + MaxAmmo * RefillRate * AirRearmMult * Dt);
            }
        }
        if (Def.Category == EWW3Category::Infantry && Health < MaxHealth && Terr->IsNearFriendlyHospital(Team, MyLoc))
        {
            const float HealPct = Spec ? Spec->Economy.FieldHospitalHealPctPerSec : 0.015f;
            Health = FMath::Min(MaxHealth, Health + MaxHealth * HealPct * Dt);
        }
        if (Def.Cls == TEXT("dozer"))
        {
            Terr->RepairCraterAt(MyLoc, Dt * 0.40f);
        }
    }

    // Out-of-combat Veterancy Rank 3 regen (5 HP/s) & Bloc Nanocoat vehicle regen
    if (W && Health < MaxHealth)
    {
        const float NowSec = W->GetTimeSeconds();
        if ((NowSec - LastHitTime) >= 6.f && (NowSec - LastFireTime) >= 6.f)
        {
            if (VetRank >= 3)
            {
                Health = FMath::Min(MaxHealth, Health + WW3CombatRules::VetRank3RegenPerSec * Dt);
            }
            if (Def.Category == EWW3Category::Vehicle && TS && TS->ActiveMods.VehicleRegenPerSec > 0.f)
            {
                Health = FMath::Min(MaxHealth, Health + TS->ActiveMods.VehicleRegenPerSec * Dt);
            }
        }
    }

    // Repair Revetment (Rev:REP): +12 HP/s repair + crit clearing + ammo refill within 1400 UU
    if (GM->IsNearFriendlyRevetment(Team, EWW3RevetmentKind::Repair, GetActorLocation()))
    {
        if (Health < MaxHealth || HasAnyVehicleCrit()) ApplyFieldRepair(12.f * Dt, Dt);
        if (MaxAmmo > 0.f && Ammo < MaxAmmo) Ammo = FMath::Min(MaxAmmo, Ammo + Dt * 3.0f);
    }
    if (GM->MatchMode == EWW3MatchMode::TestRange && GM->bGodInfAmmo && MaxAmmo > 0.f)
    {
        Ammo = MaxAmmo;
    }

    CoverTimer -= Dt;
    if (CoverTimer <= 0.f)
    {
        CoverTimer = 0.25f;
        RefreshCoverStateAndSlots(false, FVector::ZeroVector);
    }

    const float CoverRecoveryMult = (CurrentCover != EWW3CoverLevel::None) ? WW3CombatConst::SuppressionCoverDecayMult : 1.f;
    const float OfficerSupBonus = (OfficerAuraTimer > 0.f) ? 1.55f : 1.f;
    Suppression = FMath::Max(0.f, Suppression - WW3CombatConst::SuppressionDecayPerSec * CoverRecoveryMult * OfficerSupBonus * Dt);
    if (!IsSuppressed())
    {
        Morale = FMath::Min(100.f, Morale + 3.0f * Dt * (F ? F->Morale.Courage : 1.f) * OfficerSupBonus);
    }
    if (OfficerAuraTimer > 0.f)
    {
        Morale = FMath::Min(100.f, Morale + 4.5f * Dt);
    }

    // Reset auto-withdraw flag if tank is repaired back above 55% HP
    if (bWoundedAutoWithdrew && GetHealthRatio() > 0.55f)
    {
        bWoundedAutoWithdrew = false;
    }

    // Autonomous infantry self-preservation: seek & sprint to nearest cover within 650 UU when under fire in the open!
    if (Def.Category == EWW3Category::Infantry && !bHasMove && !bInDugout && !bInGarrison && !bHasPendingCoverSprint
        && CurrentCover == EWW3CoverLevel::None && AutoCoverSeekCooldown <= 0.f)
    {
        const float NowSec = W ? W->GetTimeSeconds() : 0.f;
        const bool bUnderFire = (Suppression >= 0.25f) || ((NowSec - LastHitTime) <= 3.0f && LastHitTime > 0.f);
        if (bUnderFire)
        {
            AutoCoverSeekCooldown = 1.8f;
            FVector ThreatDir2D = LastDamageSourceDir.IsNearlyZero() ? FVector::ZeroVector : (-LastDamageSourceDir).GetSafeNormal2D();
            RefreshCoverStateAndSlots(true, ThreatDir2D, 650.f);
        }
    }

    // Auto-evade active telegraphed artillery/missile danger zones
    if (!IsBuilding() && !bInGarrison && !bPlayerRetreating && !bForceFireGround && !bForceFireEntity
        && Def.Category != EWW3Category::Aircraft && GIncomingDangerZones.Num() > 0 && W)
    {
        const float NowSec = W->GetTimeSeconds();
        const FVector MyPos = GetActorLocation();
        for (int32 zi = GIncomingDangerZones.Num() - 1; zi >= 0; --zi)
        {
            const FWW3IncomingDangerZone& Z = GIncomingDangerZones[zi];
            if (NowSec > Z.ExpireWorldTime || (Z.ExpireWorldTime - NowSec > 12.f))
            {
                GIncomingDangerZones.RemoveAtSwap(zi);
                continue;
            }
            const float TriggerR = Z.RadiusUU + VisualRadius;
            if (FVector::DistSquared2D(MyPos, Z.Pos) <= FMath::Square(TriggerR) && !bHasMove)
            {
                OrderScatter(Z.Pos, static_cast<int32>(GetUniqueID() % 5u), 5);
                break;
            }
        }
    }

    bool bInLeaderAura = false;
    if (AWW3Entity* Ldr = GM->FindLeader(Team))
    {
        bInLeaderAura = (Ldr == this) || FVector::DistSquared2D(Ldr->GetActorLocation(), GetActorLocation()) <= FMath::Square(3200.f);
    }

    float BuffDmg = 0.f;
    bool bFearlessBuff = false;
    UWW3MoraleSubsystem* MorSub = W ? W->GetSubsystem<UWW3MoraleSubsystem>() : nullptr;
    if (MorSub)
    {
        MorSub->IsTeamLocationBuffed(Team, GetActorLocation(), BuffDmg, bFearlessBuff);
        if (bFearlessBuff)
        {
            Suppression = FMath::Max(0.f, Suppression - Dt * 0.6f);
            Morale = FMath::Min(100.f, Morale + Dt * 12.f);
        }
    }

    if (RoutTimer > 0.f)
    {
        RoutTimer -= Dt;
        if (RoutTimer <= 0.f) Morale = FMath::Max(Morale, 48.f);
    }
    else if (MorSub && (!GM || GM->MatchMode != EWW3MatchMode::TestRange) &&
             MorSub->ShouldUnitRout(Doctrine, GetMoraleRatio(), bInSupplyArea, bInLeaderAura, bFearlessBuff))
    {
        if (Def.Category == EWW3Category::Infantry)
        {
            TriggerMoraleRout();
        }
        else if (!bAbandoned && AbandonGraceTimer <= 0.f && Def.Category == EWW3Category::Vehicle
                 && Def.Armor == TEXT("heavy") && Doctrine != EWW3MoraleDoctrine::Zealous
                 && GetHealthRatio() < WW3CombatRules::CrewBailMoraleHPFrac)
        {
            TriggerCrewBailOut();
        }
    }
}

void AWW3Entity::TickMovement(float Dt)
{
    bIsCurrentlyMoving = false;
    const float ClampedDt = FMath::Clamp(Dt, 0.001f, 0.05f);
    UWorld* W = GetWorld();
    UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;
    UWW3PhysicsSubsystem* PhysSys = W ? W->GetSubsystem<UWW3PhysicsSubsystem>() : nullptr;
    const EWW3NavDomain NavDom = GetNavDomain();
    const bool bIsJet          = IsJetAircraft();
    const bool bIsDrone        = IsDroneAircraft();
    const bool bIsSuicideDrone = IsSuicideDrone();
    const bool bIsHeli         = IsHeliAircraft();
    const float TimeSec        = W ? W->TimeSeconds : 0.f;
    const float UnitPhase      = static_cast<float>(GetUniqueID()) * 1.37f;
    if (JetBreakawayTimer > 0.f)
    {
        JetBreakawayTimer = FMath::Max(0.f, JetBreakawayTimer - ClampedDt);
    }

    // 1. Gather domain-partitioned local neighbors via O(1) shared Spatial Hash Grid (zero heap allocs!)
    // Aircraft only avoids Aircraft; Naval only avoids Naval; Ground only avoids Ground (zero bridge/ship cross-collisions!)
    const FVector MyLoc = GetActorLocation();
    const float SelfAgentRadius = GetPathAgentRadiusUU();
    NeighborsScratch.Reset();
    NeighborMetaScratch.Reset();
    if (GM && W)
    {
        const FWW3SpatialHashGrid& Grid = GM->GetEntitySpatialGrid();
        const TArray<FWW3EntitySpatialEntry>& Entries = GM->GetEntitySpatialEntries();
        const float GatherR = FMath::Max(1600.f, VisualRadius * 5.2f);
        const float GatherR2 = GatherR * GatherR;
        const bool bSelfAir   = (Def.Category == EWW3Category::Aircraft);
        const bool bSelfNaval = (Def.Category == EWW3Category::Naval);
        Grid.QueryRadius(static_cast<float>(MyLoc.X), static_cast<float>(MyLoc.Y), GatherR, [&](int32 EntryIdx) -> bool
        {
            const FWW3EntitySpatialEntry& Entry = Entries[EntryIdx];
            AWW3Entity* Other = Entry.Entity.Get();
            if (!Other || Other == this || !Other->IsAlive()) return true;
            const bool bOtherAir   = (Entry.Category == EWW3Category::Aircraft);
            const bool bOtherNaval = (Entry.Category == EWW3Category::Naval);
            if (bSelfAir != bOtherAir || bSelfNaval != bOtherNaval) return true;
            const float DX = static_cast<float>(Entry.Pos.X) - static_cast<float>(MyLoc.X);
            const float DY = static_cast<float>(Entry.Pos.Y) - static_cast<float>(MyLoc.Y);
            if (DX * DX + DY * DY > GatherR2) return true;
            FWW3NavAgentState NS;
            NS.Pos         = Entry.Pos;
            NS.Vel         = Entry.Vel;
            NS.RadiusUU    = Entry.RadiusUU;
            NS.MassTons    = Entry.MassTons;
            NS.TeamId      = Entry.Team;
            NS.bIsBuilding = Entry.bIsBuilding;
            NS.bIsMoving   = Entry.bIsMoving;
            NeighborsScratch.Add(NS);

            FWW3NeighborMeta Meta;
            Meta.MoveGroupId   = Other->MoveOrderGroupId;
            Meta.bHasMoveOrder = Other->HasMoveOrder();
            NeighborMetaScratch.Add(Meta);
            return true;
        });
    }

    FWW3NavAgentState SelfState;
    SelfState.Pos         = FVector2D(MyLoc.X, MyLoc.Y);
    SelfState.Vel         = CurrentVel2D;
    SelfState.RadiusUU    = VisualRadius * 0.88f;
    SelfState.MassTons    = VehiclePhys.MassTons;
    SelfState.TeamId      = Team;
    SelfState.bIsBuilding = false;
    SelfState.bIsMoving   = false;

    // Compute gentle orthogonal yield vector for idle units when an approaching moving friendly will pass within 1.2s
    auto ComputeIdleFriendlyYieldDir = [&](FVector2D& OutYieldDir) -> bool
    {
        OutYieldDir = FVector2D::ZeroVector;
        if (!PathSys || NeighborsScratch.IsEmpty() || bInDugout || IsBuilding() || NavDom == EWW3NavDomain::Aircraft)
        {
            return false;
        }
        const uint32 TieSeed = (UniqueEntityId != 0u) ? UniqueEntityId : GetUniqueID();
        FVector2D AccumYield = FVector2D::ZeroVector;
        for (const FWW3NavAgentState& N : NeighborsScratch)
        {
            if (!N.bIsMoving || N.bIsBuilding || N.TeamId != Team) continue;
            const float NSpdSq = static_cast<float>(N.Vel.SizeSquared());
            if (NSpdSq < 900.f) continue;
            const float NSpd = FMath::Sqrt(NSpdSq);
            const FVector2D NDir(static_cast<float>(N.Vel.X) / NSpd, static_cast<float>(N.Vel.Y) / NSpd);
            const FVector2D RelToSelf(static_cast<float>(MyLoc.X - N.Pos.X), static_cast<float>(MyLoc.Y - N.Pos.Y));
            const float ProjAhead = static_cast<float>(FVector2D::DotProduct(RelToSelf, NDir));
            const float LookAheadDist = FMath::Clamp(NSpd * 1.2f, SelfState.RadiusUU + N.RadiusUU + 80.f, 1200.f);
            if (ProjAhead <= -N.RadiusUU * 0.5f || ProjAhead >= LookAheadDist) continue;

            const FVector2D PerpRight(-NDir.Y, NDir.X);
            const float LatOffset = static_cast<float>(FVector2D::DotProduct(RelToSelf, PerpRight));
            const float CorridorHalfW = SelfState.RadiusUU + N.RadiusUU + 65.f;
            if (FMath::Abs(LatOffset) >= CorridorHalfW) continue;

            const float SideSign = (FMath::Abs(LatOffset) >= 10.f)
                ? ((LatOffset >= 0.f) ? 1.f : -1.f)
                : (((TieSeed & 1u) == 0u) ? 1.f : -1.f);
            FVector2D YieldDir = PerpRight * SideSign;
            if (PathSys->IsGridBuilt())
            {
                const float ProbeDist = SelfState.RadiusUU + 90.f;
                const FVector ProbeA(MyLoc.X + YieldDir.X * ProbeDist, MyLoc.Y + YieldDir.Y * ProbeDist, MyLoc.Z);
                if (!PathSys->IsTraversable(ProbeA, NavDom))
                {
                    const FVector ProbeB(MyLoc.X - YieldDir.X * ProbeDist, MyLoc.Y - YieldDir.Y * ProbeDist, MyLoc.Z);
                    if (PathSys->IsTraversable(ProbeB, NavDom))
                    {
                        YieldDir = -YieldDir;
                    }
                    else
                    {
                        continue;
                    }
                }
            }
            const float Urgency = FMath::Clamp(1.f - (ProjAhead / FMath::Max(1.f, LookAheadDist)), 0.25f, 1.f);
            AccumYield += YieldDir * Urgency;
        }
        if (static_cast<float>(AccumYield.SizeSquared()) > 1e-4f)
        {
            OutYieldDir = AccumYield.GetSafeNormal();
            return true;
        }
        return false;
    };

    // Helper: resolve pure non-penetration HardPush + idle friendly orthogonal yielding so idle units clear ramps/chokes/bridges cleanly
    auto ApplyStationarySeparation = [&](float PushScale, bool bAllowFriendlyYield)
    {
        if (!PathSys || NeighborsScratch.IsEmpty()) return;
        FVector2D HardPush = FVector2D::ZeroVector;
        PathSys->ComputeIntelligentSteering(SelfState, FVector2D::ZeroVector, 120.f, NavDom, NeighborsScratch, HardPush);
        FVector2D TotalDelta(static_cast<float>(HardPush.X) * PushScale, static_cast<float>(HardPush.Y) * PushScale);

        if (bAllowFriendlyYield && !bInDugout && !IsBuilding() && NavDom != EWW3NavDomain::Aircraft)
        {
            FVector2D YieldDir = FVector2D::ZeroVector;
            if (ComputeIdleFriendlyYieldDir(YieldDir))
            {
                const float YieldSpeed = FMath::Clamp(Def.Speed * 5.0f, 110.f, 220.f);
                const FVector2D YieldStep = YieldDir * (YieldSpeed * ClampedDt);
                const FVector YieldCand(MyLoc.X + YieldStep.X, MyLoc.Y + YieldStep.Y, MyLoc.Z);
                if (!PathSys->IsGridBuilt() || PathSys->IsTraversable(YieldCand, NavDom))
                {
                    TotalDelta += YieldStep;
                }
            }
        }

        if (static_cast<float>(TotalDelta.SizeSquared()) > 0.25f)
        {
            FVector Loc = MyLoc;
            Loc.X = FMath::Clamp(static_cast<float>(Loc.X + TotalDelta.X), -21600.f, 21600.f);
            Loc.Y = FMath::Clamp(static_cast<float>(Loc.Y + TotalDelta.Y), -15200.f, 15200.f);
            bool bDummyBridge = false;
            if (PathSys->IsGridBuilt() && NavDom != EWW3NavDomain::Aircraft)
            {
                PathSys->ClampPositionToBridgeOrLand(Loc, VisualRadius * 0.82f, NavDom, bDummyBridge);
            }
            if (Def.Category == EWW3Category::Naval)
            {
                Loc.Z = -65.f + FMath::Sin(TimeSec * 1.15f + UnitPhase) * 5.0f;
            }
            else if (Def.Category == EWW3Category::Aircraft)
            {
                Loc.Z = BaseZ + FMath::Sin(TimeSec * 1.65f + UnitPhase) * (bIsJet ? 16.f : (bIsDrone ? 14.f : 22.f));
            }
            else
            {
                Loc.Z = BaseZ;
            }
            SetActorLocation(Loc);
        }
    };

    if (bInGarrison)
    {
        CurrentVel2D = FVector2D::ZeroVector;
        if (AActor* Bld = GarrisonedBuilding.Get(); IsValid(Bld))
        {
            SetActorLocation(Bld->GetActorLocation());
        }
        return;
    }

    if (bInDugout)
    {
        CurrentVel2D = FVector2D::ZeroVector;
        ApplyStationarySeparation(0.35f, false);
        return;
    }

    // 2. Resolve current strategic goal & waypoint progression (A* + String-Pulled Pathfinding!)
    FVector Goal = MoveTarget;
    bool bGo = false;
    bool bHasSuicideDiveTarget = false;
    FVector SuicideDiveTargetPos = FVector::ZeroVector;
    float SuicideDiveTargetRadius = 0.f;
    AWW3Entity* SuicideDiveTargetEnt = nullptr;
    const bool bTestRange = (GM && GM->MatchMode == EWW3MatchMode::TestRange);
    const bool bTRDefendOrPassive = (bTestRange && Team != 0 &&
        (GM->TestRangeAIMode == EWW3TestRangeAI::Passive || GM->TestRangeAIMode == EWW3TestRangeAI::DefendOnly));

    if (bForceFireGround && !IsBuilding())
    {
        if (bIsSuicideDrone)
        {
            // Suicide drones dive all the way into the ordered ground impact point — NEVER stop at 0.90*RangeUU!
            Goal = ForceFireLocation;
            bGo = true;
            bHasSuicideDiveTarget = true;
            SuicideDiveTargetPos = ForceFireLocation;
            SuicideDiveTargetRadius = 0.f;
            SuicideDiveTargetEnt = nullptr;
        }
        else if (bIsJet)
        {
            // Jets execute straight-in attack run + banked breakaway pass (never freeze at 0.90*RangeUU)
            Goal = ForceFireLocation;
            bGo = true;
        }
        else
        {
            const float DistToFF = static_cast<float>(FVector::Dist2D(ForceFireLocation, MyLoc));
            if (DistToFF > RangeUU() * 0.90f)
            {
                Goal = ForceFireLocation;
                bGo = true;
                if (PathWaypoints.IsEmpty() && PathSys && PathSys->IsGridBuilt() && NavDom != EWW3NavDomain::Aircraft)
                {
                    RequestPathTo(Goal, false);
                }
            }
            else
            {
                bHasMove = false;
                bGo = false;
            }
        }
    }
    else if (bForceFireEntity && !IsBuilding())
    {
        AWW3Entity* FFT = ForceFireTarget.Get();
        if (!FFT || !FFT->IsAlive())
        {
            bForceFireEntity = false;
            ForceFireTarget.Reset();
            bHasMove = false;
            bGo = false;
        }
        else if (bIsSuicideDrone)
        {
            Goal = FFT->GetActorLocation();
            bGo = true;
            bHasSuicideDiveTarget = true;
            SuicideDiveTargetPos = FFT->GetActorLocation();
            SuicideDiveTargetRadius = FFT->GetSelectRadius();
            SuicideDiveTargetEnt = FFT;
        }
        else if (bIsJet)
        {
            Goal = FFT->GetActorLocation();
            bGo = true;
        }
        else
        {
            const FVector FFTLoc = FFT->GetActorLocation();
            const float DistToFFCenter = static_cast<float>(FVector::Dist2D(FFTLoc, MyLoc));
            const float DistToFF = DistToFFCenter - FFT->GetSelectRadius();
            if (DistToFF > RangeUU() * 0.90f)
            {
                Goal = FFTLoc;
                bGo = true;
                const float MoveThresh = FMath::Max(240.f, DistToFFCenter * 0.22f);
                const bool bShifted = !bHasLastPursuitTargetPos
                    || (static_cast<float>(FVector::Dist2D(FFTLoc, LastPursuitTargetPos)) > MoveThresh);
                PathReplanTimer -= ClampedDt;
                if ((PathWaypoints.IsEmpty() || bShifted || PathReplanTimer <= 0.f) && PathSys && PathSys->IsGridBuilt() && NavDom != EWW3NavDomain::Aircraft)
                {
                    RequestPathTo(Goal, false);
                    LastPursuitTargetPos = FFTLoc;
                    bHasLastPursuitTargetPos = true;
                    PathReplanTimer = FMath::Clamp(DistToFFCenter / 2200.f, 0.35f, 1.8f);
                }
            }
            else
            {
                bHasMove = false;
                bGo = false;
            }
        }
    }
    else if (AWW3Entity* T = AttackTarget.Get())
    {
        if (!T->IsAlive())
        {
            AttackTarget = nullptr;
            bExplicitAttackOrder = false;
            bHasLastPursuitTargetPos = false;
        }
        else if (!bTRDefendOrPassive && (!bTestRange || bExplicitAttackOrder || bAttackMove))
        {
            if (bIsSuicideDrone)
            {
                // Suicide drones accelerate straight into contact impact — NEVER stop at 0.88*RangeUU or orbit at 380 UU!
                Goal = T->GetActorLocation();
                bGo = true;
                bHasSuicideDiveTarget = true;
                SuicideDiveTargetPos = T->GetActorLocation();
                SuicideDiveTargetRadius = T->GetSelectRadius();
                SuicideDiveTargetEnt = T;
            }
            else if (bIsJet)
            {
                Goal = T->GetActorLocation();
                bGo = true;
            }
            else
            {
                const FVector TLoc = T->GetActorLocation();
                const float Dist = static_cast<float>(FVector::Dist2D(TLoc, MyLoc));
                const float MinRngUU = (Def.MinRange > 0.f && GM) ? (Def.MinRange * GM->UUPerSimPx) : 0.f;
                const float EdgeDist = Dist - T->GetSelectRadius();
                if (MinRngUU > 0.f && EdgeDist < MinRngUU && !IsBuilding() && !bInDugout)
                {
                    // Artillery / mortar MinRange automatic backing out: compute passable kite point at MinRngUU + 220 UU!
                    FVector AwayDir = (MyLoc - TLoc).GetSafeNormal2D();
                    if (AwayDir.IsNearlyZero())
                    {
                        AwayDir = -GetActorForwardVector().GetSafeNormal2D();
                        if (AwayDir.IsNearlyZero()) AwayDir = FVector(-1.f, 0.f, 0.f);
                    }
                    FVector RawKite = TLoc + AwayDir * (MinRngUU + T->GetSelectRadius() + 220.f);
                    RawKite.Z = BaseZ;
                    FVector KiteDest = RawKite;
                    if (PathSys && PathSys->IsGridBuilt() && NavDom != EWW3NavDomain::Aircraft)
                    {
                        KiteDest = PathSys->ClampToNearestTraversableForStart(MyLoc, RawKite, NavDom, SelfAgentRadius);
                    }
                    Goal = KiteDest;
                    bGo = true;
                    PathReplanTimer -= ClampedDt;
                    if (PathWaypoints.IsEmpty() || PathReplanTimer <= 0.f
                        || static_cast<float>(FVector::Dist2D(PathWaypoints.Last(), KiteDest)) > 260.f)
                    {
                        RequestPathTo(KiteDest, false);
                        PathReplanTimer = 0.65f;
                    }
                }
                else if (Dist > RangeUU() * 0.88f + T->GetSelectRadius())
                {
                    Goal = TLoc;
                    bGo = true;
                    const float MoveThresh = FMath::Max(240.f, Dist * 0.22f);
                    const bool bShifted = !bHasLastPursuitTargetPos
                        || (static_cast<float>(FVector::Dist2D(TLoc, LastPursuitTargetPos)) > MoveThresh);
                    PathReplanTimer -= ClampedDt;
                    if (PathWaypoints.IsEmpty() || bShifted || PathReplanTimer <= 0.f)
                    {
                        RequestPathTo(Goal, false);
                        LastPursuitTargetPos = TLoc;
                        bHasLastPursuitTargetPos = true;
                        PathReplanTimer = FMath::Clamp(Dist / 2200.f, 0.35f, 1.8f);
                    }
                }
            }
        }
    }

    // Suicide Drone terminal kamikaze dive trigger (<= 3200 UU) & immediate contact detonation (<= TargetRadius + 115 UU)
    if (bIsSuicideDrone && bHasSuicideDiveTarget)
    {
        const float DistToDive2D = FVector::Dist2D(SuicideDiveTargetPos, MyLoc);
        if (DistToDive2D <= SuicideDiveTargetRadius + 115.f)
        {
            const FVector ImpactLoc(SuicideDiveTargetPos.X, SuicideDiveTargetPos.Y, SuicideDiveTargetPos.Z + 40.f);
            SetActorLocation(ImpactLoc);
            DetonateKamikaze(ImpactLoc, SuicideDiveTargetEnt);
            return;
        }
        if (DistToDive2D <= 3200.f)
        {
            bKamikazeDiving = true;
            if (!bKamikazeDiveSoundPlayed)
            {
                bKamikazeDiveSoundPlayed = true;
                if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
                {
                    Aud->PlayDroneDiveSound(MyLoc, IsFPVDrone());
                }
            }
        }
        else
        {
            bKamikazeDiving = false;
            bKamikazeDiveSoundPlayed = false;
        }
    }
    else if (bKamikazeDiving)
    {
        bKamikazeDiving = false;
        bKamikazeDiveSoundPlayed = false;
    }
    if (!bGo && !bForceFireGround && !bForceFireEntity && bHasMove)
    {
        if (bAttackMove && (AttackTarget.IsValid() || bEngagingMassTarget)) { bGo = false; }
        else
        {
            Goal = MoveTarget;
            bGo = true;
            if (PathWaypoints.IsEmpty() && PathSys && PathSys->IsGridBuilt() && NavDom != EWW3NavDomain::Aircraft)
            {
                RequestPathTo(Goal, Def.Cls == TEXT("harv") || Def.Cls == TEXT("dozer"));
                if (!bHasMove)
                {
                    bGo = false;
                }
            }
        }
    }

    // Dynamic building-placement replanning: when NavGrid generation changes, stagger-check remaining segments and steer smoothly around new structures!
    if (bGo && NavDom != EWW3NavDomain::Aircraft && PathSys && PathSys->IsGridBuilt()
        && PathWaypoints.Num() > 0 && PathWaypointIdx < PathWaypoints.Num()
        && PathSys->GetNavGeneration() != PathNavGen)
    {
        const uint32 StaggerId = (UniqueEntityId != 0u) ? UniqueEntityId : GetUniqueID();
        if ((StaggerId % 4u) == static_cast<uint32>(GFrameCounter % 4ULL))
        {
            bool bSegmentBlocked = !PathSys->IsSegmentTraversable(MyLoc, PathWaypoints[PathWaypointIdx], NavDom, SelfAgentRadius);
            if (!bSegmentBlocked)
            {
                for (int32 wi = PathWaypointIdx; wi + 1 < PathWaypoints.Num(); ++wi)
                {
                    if (!PathSys->IsSegmentTraversable(PathWaypoints[wi], PathWaypoints[wi + 1], NavDom, SelfAgentRadius))
                    {
                        bSegmentBlocked = true;
                        break;
                    }
                }
            }
            if (bSegmentBlocked)
            {
                RequestPathTo(Goal, bLastAvoidThreat);
                if (bHasMove && !AttackTarget.IsValid() && !bForceFireGround && !bForceFireEntity)
                {
                    Goal = MoveTarget;
                }
                else if (!bHasMove && !AttackTarget.IsValid() && !bForceFireGround && !bForceFireEntity)
                {
                    bGo = false;
                }
            }
            else
            {
                PathNavGen = PathSys->GetNavGeneration();
            }
        }
    }

    const float FinalArriveR = bIsSuicideDrone ? 180.f : FMath::Max(85.f, SelfAgentRadius * 0.72f);

    // Advance along A* string-pulled waypoints cleanly
    FVector ActiveWaypoint = Goal;
    if (bGo && PathWaypoints.Num() > 0)
    {
        const int32 PrevWPIdx = PathWaypointIdx;
        while (PathWaypointIdx < PathWaypoints.Num())
        {
            const float ArriveR = (PathWaypointIdx == PathWaypoints.Num() - 1)
                ? FinalArriveR
                : FMath::Max(230.f, SelfAgentRadius * 1.45f);
            if (static_cast<float>(FVector::DistSquared2D(MyLoc, PathWaypoints[PathWaypointIdx])) <= FMath::Square(ArriveR))
            {
                ++PathWaypointIdx;
            }
            else
            {
                break;
            }
        }
        if (PathWaypointIdx != PrevWPIdx)
        {
            BestGoalDist = TNumericLimits<float>::Max();
            NoProgressTimer = 0.f;
            StuckEscalation = 0;
        }
        if (PathWaypointIdx < PathWaypoints.Num())
        {
            ActiveWaypoint = PathWaypoints[PathWaypointIdx];
        }
        else
        {
            const bool bFinishedMove = (bHasMove && !AttackTarget.IsValid() && !bForceFireGround && !bForceFireEntity);
            if (bFinishedMove)
            {
                bHasMove = false;
                bPlayerRetreating = false;
            }
            bGo = false;
            const FVector ArrivalDir2D = (Goal - MyLoc).GetSafeNormal2D();
            PathWaypoints.Reset();
            PathWaypointIdx = 0;
            ResetPathProgressTracking();
            if (bFinishedMove && AdvanceWaypointQueue())
            {
                Goal = MoveTarget;
                ActiveWaypoint = (PathWaypoints.Num() > 0) ? PathWaypoints[0] : Goal;
                bGo = bHasMove;
            }
            else if (bFinishedMove && !PendingGarrisonTarget.IsValid() && Def.Category == EWW3Category::Infantry && !bInDugout && !bInGarrison)
            {
                RefreshCoverStateAndSlots(true, ArrivalDir2D);
            }
        }
    }

    // SC2 / CoH3 Group & Neighbor-Occupied Arrival: zero destination dancing when a friendly already occupies the goal cone!
    const bool bPureMoveOrder = (bHasMove && !bExplicitAttackOrder && !AttackTarget.IsValid()
        && !bForceFireGround && !bForceFireEntity && !bHasSuicideDiveTarget);
    if (bGo && bPureMoveOrder && NavDom != EWW3NavDomain::Aircraft)
    {
        const float DistToFinalGoal = static_cast<float>(FVector::Dist2D(MyLoc, MoveTarget));
        const float GroupArrivalZone = FMath::Max(420.f, SelfAgentRadius * 3.0f);
        const float ProgressSpeed = bHasPrevTickGoalDist ? ((PrevTickGoalDist - DistToFinalGoal) / ClampedDt) : 100.f;
        PrevTickGoalDist = DistToFinalGoal;
        bHasPrevTickGoalDist = true;

        if (DistToFinalGoal <= GroupArrivalZone && ProgressSpeed < 20.f)
        {
            const FVector2D ToGoal2D(static_cast<float>(MoveTarget.X - MyLoc.X), static_cast<float>(MoveTarget.Y - MyLoc.Y));
            const float ToGoalLen = static_cast<float>(ToGoal2D.Size());
            const FVector2D ToGoalDir = (ToGoalLen > 1.f) ? (ToGoal2D / ToGoalLen) : FVector2D(1.f, 0.f);
            bool bFriendlyBlockingCone = false;
            for (int32 ni = 0; ni < NeighborsScratch.Num(); ++ni)
            {
                const FWW3NavAgentState& N = NeighborsScratch[ni];
                if (N.TeamId != Team || N.bIsBuilding) continue;
                const bool bMetaValid = NeighborMetaScratch.IsValidIndex(ni);
                const uint32 OtherGroupId = bMetaValid ? NeighborMetaScratch[ni].MoveGroupId : 0u;
                const bool bOtherHasMove = bMetaValid ? NeighborMetaScratch[ni].bHasMoveOrder : N.bIsMoving;
                const bool bSameGroupOrIdle = (MoveOrderGroupId != 0u && OtherGroupId == MoveOrderGroupId)
                    || (!N.bIsMoving && !bOtherHasMove);
                if (!bSameGroupOrIdle) continue;

                const FVector2D ToN(static_cast<float>(N.Pos.X - MyLoc.X), static_cast<float>(N.Pos.Y - MyLoc.Y));
                const float DistN = static_cast<float>(ToN.Size());
                const float BlockRange = SelfAgentRadius + N.RadiusUU + 150.f;
                if (DistN > 1.f && DistN <= BlockRange && static_cast<float>(FVector2D::DotProduct(ToN / DistN, ToGoalDir)) > 0.35f)
                {
                    bFriendlyBlockingCone = true;
                    break;
                }
            }
            if (bFriendlyBlockingCone)
            {
                GroupBlockTimer += ClampedDt;
                if (GroupBlockTimer >= 0.50f)
                {
                    const FVector ArrivalDir2D = (MoveTarget - MyLoc).GetSafeNormal2D();
                    bHasMove = false;
                    bPlayerRetreating = false;
                    bGo = false;
                    PathWaypoints.Reset();
                    PathWaypointIdx = 0;
                    ResetPathProgressTracking();
                    if (AdvanceWaypointQueue())
                    {
                        Goal = MoveTarget;
                        ActiveWaypoint = (PathWaypoints.Num() > 0) ? PathWaypoints[0] : Goal;
                        bGo = bHasMove;
                    }
                    else if (!PendingGarrisonTarget.IsValid() && Def.Category == EWW3Category::Infantry && !bInDugout && !bInGarrison)
                    {
                        RefreshCoverStateAndSlots(true, ArrivalDir2D);
                    }
                }
            }
            else
            {
                GroupBlockTimer = FMath::Max(0.f, GroupBlockTimer - ClampedDt * 2.f);
            }
        }
        else
        {
            GroupBlockTimer = FMath::Max(0.f, GroupBlockTimer - ClampedDt * 2.f);
        }
    }
    else
    {
        GroupBlockTimer = 0.f;
        bHasPrevTickGoalDist = false;
    }

    // In Test Range, idle ground/naval/heli units hold position (but fighter jets & suicide drones ALWAYS fly continuous realistic orbits,
    // braking vehicles decelerate physically through MaxBrakeUU, and infantry finish smooth cover-sprints!)
    const bool bVehStillBraking = (Def.Category == EWW3Category::Vehicle && CurrentVel2D.SizeSquared() > 25.f);
    const bool bInfCoverSprinting = (Def.Category == EWW3Category::Infantry && bHasPendingCoverSprint && !bInDugout && !bInGarrison);
    if (bTestRange && !bGo && !bIsJet && !bIsSuicideDrone && !bVehStillBraking && !bInfCoverSprinting)
    {
        ResetPathProgressTracking();
        if (Def.Category == EWW3Category::Aircraft && bIsHeli)
        {
            // Allow arriving/stopped helicopters to complete an authentic nose-up braking flare before leveling into hover + follow terrain AGL!
            CurrentVel2D = FMath::Vector2DInterpTo(CurrentVel2D, FVector2D::ZeroVector, ClampedDt, 3.0f);
            if (CurrentVel2D.SizeSquared() < 16.f) CurrentVel2D = FVector2D::ZeroVector;
            const float RadYaw = FMath::DegreesToRadians(static_cast<float>(GetActorRotation().Yaw));
            const FVector2D HeliFwd2D(FMath::Cos(RadYaw), FMath::Sin(RadYaw));
            const float CurHeliFwdSpeed = static_cast<float>(FVector2D::DotProduct(CurrentVel2D, HeliFwd2D));
            const float HeliFwdAccel = (CurHeliFwdSpeed - HeliLastFwdSpeed) / ClampedDt;
            HeliLastFwdSpeed = CurHeliFwdSpeed;
            HeliLastRightSpeed = 0.f;

            float TargetHoverPitch = FMath::Sin(TimeSec * 1.1f + UnitPhase) * 0.9f;
            if (HeliFwdAccel < -40.f)
            {
                const float BrakeT = FMath::Clamp((-HeliFwdAccel - 40.f) / 480.f, 0.f, 1.f);
                TargetHoverPitch = FMath::Lerp(10.0f, 15.0f, BrakeT);
            }
            BankAngle = FMath::FInterpTo(BankAngle, 0.f, ClampedDt, 3.5f);
            AircraftPitchDeg = FMath::FInterpTo(AircraftPitchDeg, TargetHoverPitch, ClampedDt, 4.2f);
            FVector L = GetActorLocation();
            L.X = FMath::Clamp(L.X + CurrentVel2D.X * ClampedDt, -21600.0, 21600.0);
            L.Y = FMath::Clamp(L.Y + CurrentVel2D.Y * ClampedDt, -15200.0, 15200.0);
            if (PathSys && PathSys->IsGridBuilt())
            {
                const float TargetZ = PathSys->SampleTerrainHeightZ(L, true) + HeliCruiseAGL;
                BaseZ = FMath::FInterpTo(BaseZ, TargetZ, ClampedDt, 2.4f);
            }
            L.Z = BaseZ + FMath::Sin(TimeSec * 1.65f + UnitPhase) * 22.f;
            SetActorLocation(L);
            return;
        }

        CurrentVel2D = (Def.Category == EWW3Category::Infantry)
            ? FMath::Vector2DInterpTo(CurrentVel2D, FVector2D::ZeroVector, ClampedDt, 10.f)
            : FVector2D::ZeroVector;
        if (CurrentVel2D.SizeSquared() < 9.f) CurrentVel2D = FVector2D::ZeroVector;
        EngineThrottle = FMath::FInterpConstantTo(EngineThrottle, 0.f, ClampedDt, 3.0f);
        LastNeutralTurnNorm = FMath::FInterpTo(LastNeutralTurnNorm, 0.f, ClampedDt, 6.f);
        const bool bCanIdleYieldTR = (!bInDugout && !IsBuilding() && !bForceFireGround && !bForceFireEntity && NavDom != EWW3NavDomain::Aircraft);
        ApplyStationarySeparation(0.85f, bCanIdleYieldTR);
        if (Def.Category == EWW3Category::Vehicle)
        {
            UWW3PhysicsSubsystem::StepSuspension(Suspension, VehiclePhys, 0.f, 0.f, 0.f, ClampedDt);
        }
        else if (Def.Category == EWW3Category::Aircraft)
        {
            BankAngle = FMath::FInterpTo(BankAngle, 0.f, ClampedDt, 3.5f);
            AircraftPitchDeg = FMath::FInterpTo(AircraftPitchDeg, 0.f, ClampedDt, 3.5f);
            if (bIsJet && JetAfterburnerComp)
            {
                UpdateJetAfterburnerPlumes(TimeSec, 0.35f, false);
            }
            FVector L = GetActorLocation();
            L.Z = BaseZ + FMath::Sin(TimeSec * 1.65f + UnitPhase) * (bIsJet ? 16.f : 14.f);
            SetActorLocation(L);
        }
        else if (Def.Category == EWW3Category::Naval)
        {
            FVector L = GetActorLocation();
            L.Z = -65.f + FMath::Sin(TimeSec * 1.15f + UnitPhase) * 5.0f;
            SetActorLocation(L);
        }
        return;
    }

    const EWW3SuppressionState SupSt = GetSuppressionState();
    const bool bPinned = (SupSt == EWW3SuppressionState::Pinned && !IsRouting());
    const bool bVehImmobilized = (Def.Category == EWW3Category::Vehicle)
        && (HasVehicleCrit(EWW3VehicleCritType::Immobilized) || DriverStunTimer > 0.f);
    float CritSpdK = 1.f;
    if (Def.Category == EWW3Category::Vehicle)
    {
        if (HasVehicleCrit(EWW3VehicleCritType::EngineDamaged)) CritSpdK *= WW3CombatConst::EngineDamagedSpeedMult;
        if (HasVehicleCrit(EWW3VehicleCritType::DriverKilled))  CritSpdK *= WW3CombatConst::DriverKilledSpeedMult;
    }

    const float WeatherK = GM
        ? ((Def.Category == EWW3Category::Aircraft) ? FMath::Max(0.35f, GM->CurrentWeather.Air) : GM->CurrentWeather.Spd)
        : 1.0f;
    const float SupSpeedK = IsRouting() ? 1.32f
        : (bPlayerRetreating ? WW3CombatRules::PlayerRetreatSpeedMult : FWW3CombatMechanics::GetSuppressionSpeedMultiplier(SupSt));
    const FWW3TeamState* TS = GM ? GM->GetTeamConst(Team) : nullptr;
    float DoctrineSpdK = 1.f;
    if (TS) DoctrineSpdK *= FMath::Max(0.25f, TS->ActiveMods.MoveSpeedMult);
    if (TS && TS->ActivePosture == EWW3StrategicPosture::Blitz) DoctrineSpdK *= 1.15f;
    if (Stance == EWW3TacticalStance::PullBack && !bPlayerRetreating) DoctrineSpdK *= 1.25f;
    if (RaidLeadAuraTimer > 0.f) DoctrineSpdK *= 1.15f;
    if (const FWW3FactionDef* FacD = GM ? GM->GetFaction(FactionKey) : nullptr; FacD && TS && !TS->bCommanderLost)
    {
        DoctrineSpdK *= (1.f + FacD->Commander.SpeedBonus);
    }
    const float TerrainSpdK = (PathSys && PathSys->IsGridBuilt()) ? PathSys->GetTerrainSpeedMultiplier(MyLoc, NavDom) : 1.0f;
    const float MaxSpeed = (bPinned || bVehImmobilized || Def.Speed <= 0.f) ? 0.f : (Def.Speed * (GM ? GM->UUPerSimPx : 10.f) * WeatherK * SupSpeedK * DoctrineSpdK * TerrainSpdK * CritSpdK);

    // 3. Preferred velocity vector + Jets/Drones continuous aerodynamic flight, kamikaze terminal dives & banked breakaway passes
    FVector2D PrefVel = FVector2D::ZeroVector;
    if (bIsSuicideDrone && bKamikazeDiving && bHasSuicideDiveTarget && MaxSpeed > 1.f)
    {
        // Terminal kamikaze dive: accelerate 1.45x straight toward the target's exact position (NO orbiting or braking!)
        const FVector2D ToDive(SuicideDiveTargetPos.X - MyLoc.X, SuicideDiveTargetPos.Y - MyLoc.Y);
        const float DiveD = ToDive.Size();
        const FVector2D DiveDir = (DiveD > 1.f)
            ? (ToDive / DiveD)
            : FVector2D(GetActorForwardVector().X, GetActorForwardVector().Y).GetSafeNormal();
        PrefVel = DiveDir * (MaxSpeed * 1.45f);
        bGo = true;
    }
    else if (bIsJet && MaxSpeed > 1.f)
    {
        // Realistic fixed-wing fighter jet physics: ALWAYS maintain forward airspeed (>= 0.55*MaxSpeed),
        // fly straight-in attack runs -> ordnance release -> banked breakaway/re-attack pass,
        // and orbit a wide 4600 UU racetrack/loiter pattern when patrolling/idle in BOTH Battle & Test Range!
        const FVector Fwd3 = GetActorForwardVector().GetSafeNormal2D();
        const FVector Right3 = GetActorRightVector().GetSafeNormal2D();
        const FVector2D Fwd2D(static_cast<float>(Fwd3.X), static_cast<float>(Fwd3.Y));
        const FVector2D Right2D(static_cast<float>(Right3.X), static_cast<float>(Right3.Y));

        AWW3Entity* JetTarget = (bForceFireEntity && ForceFireTarget.IsValid() && ForceFireTarget->IsAlive())
            ? ForceFireTarget.Get()
            : AttackTarget.Get();
        const bool bJetEngageEntity = (JetTarget != nullptr && JetTarget->IsAlive()
            && (bForceFireEntity || (!bTRDefendOrPassive && (!bTestRange || bExplicitAttackOrder || bAttackMove))));
        if (bForceFireGround || bJetEngageEntity)
        {
            const FVector AimPos = bForceFireGround ? ForceFireLocation : JetTarget->GetActorLocation();
            DroneOrbitCenter = FVector2D(
                FMath::Clamp(static_cast<float>(AimPos.X), -16000.f, 16000.f),
                FMath::Clamp(static_cast<float>(AimPos.Y), -10000.f, 10000.f));
            bHasDroneOrbitCenter = true;

            const FVector2D ToT(static_cast<float>(AimPos.X - MyLoc.X), static_cast<float>(AimPos.Y - MyLoc.Y));
            const float DistT = FMath::Max(1.f, static_cast<float>(ToT.Size()));
            const FVector2D DirT = ToT / DistT;

            if (Def.Key == TEXT("ac130"))
            {
                // True AC-130 left-hand circling broadside pylon turn (1300 UU radius, port guns aimed straight inward!)
                constexpr float PylonR = 1300.f;
                const FVector2D FromCenter(-DirT.X, -DirT.Y);
                const FVector2D LeftOrbitTang(-FromCenter.Y, FromCenter.X); // CCW -> port (-Y) points at target!
                const float RadErr = FMath::Clamp((PylonR - DistT) / PylonR, -0.75f, 0.75f);
                const FVector2D PylonDir = (LeftOrbitTang + FromCenter * RadErr).GetSafeNormal();
                PrefVel = PylonDir * (MaxSpeed * 0.62f);
            }
            else
            {
                if (JetBreakawayTimer > 0.f && DistT >= 5200.f && JetBreakawayTimer < 1.2f)
                {
                    JetBreakawayTimer = 0.f;
                }
                if (JetBreakawayTimer <= 0.f && DistT < 1300.f && FVector2D::DotProduct(Fwd2D, DirT) < 0.35f)
                {
                    // Overshot target before ordnance release: extend out on a banked breakaway & come back around cleanly!
                    JetBreakawayTimer = 2.4f;
                }

                if (JetBreakawayTimer > 0.f)
                {
                    const FVector2D BreakDir = (JetBreakawayTimer > 1.8f)
                        ? (Fwd2D * 0.90f + Right2D * (0.42f * JetOrbitTurnSign)).GetSafeNormal()
                        : (Fwd2D * 0.64f + Right2D * (0.77f * JetOrbitTurnSign)).GetSafeNormal();
                    PrefVel = BreakDir * (MaxSpeed * ((JetBreakawayTimer > 1.8f) ? 0.98f : 0.86f));
                }
                else
                {
                    // Straight-in attack run directly toward target until weapon release range!
                    PrefVel = DirT * (MaxSpeed * 0.95f);
                }
            }
            bGo = true;
        }
        else if (bGo)
        {
            FVector2D ToWP(static_cast<float>(ActiveWaypoint.X - MyLoc.X), static_cast<float>(ActiveWaypoint.Y - MyLoc.Y));
            const float D = ToWP.Size();
            if (D < 450.f && PathWaypoints.Num() <= 1)
            {
                bHasMove = false;
                bPlayerRetreating = false;
                DroneOrbitCenter = FVector2D(
                    FMath::Clamp(static_cast<float>(Goal.X), -16000.f, 16000.f),
                    FMath::Clamp(static_cast<float>(Goal.Y), -10000.f, 10000.f));
                bHasDroneOrbitCenter = true;
                PathWaypoints.Reset();
                PathWaypointIdx = 0;
                AdvanceWaypointQueue();
            }
            if (bHasMove && D > 1.f)
            {
                PrefVel = (ToWP / D) * MaxSpeed;
            }
            else
            {
                constexpr float JetOrbitR = 4600.f;
                const FVector2D ClampedCenter(
                    FMath::Clamp(static_cast<float>(DroneOrbitCenter.X), -16000.f, 16000.f),
                    FMath::Clamp(static_cast<float>(DroneOrbitCenter.Y), -10000.f, 10000.f));
                const FVector2D FromCenter(static_cast<float>(MyLoc.X - ClampedCenter.X), static_cast<float>(MyLoc.Y - ClampedCenter.Y));
                const float CurR = static_cast<float>(FromCenter.Size());
                const FVector2D RadDir = (CurR > 50.f) ? (FromCenter / CurR) : FVector2D(1.f, 0.f);
                const FVector2D TangDir(-RadDir.Y * JetOrbitTurnSign, RadDir.X * JetOrbitTurnSign);
                const float RadialCorr = FMath::Clamp((JetOrbitR - CurR) / JetOrbitR, -0.65f, 0.65f);
                const FVector2D OrbitVelDir = (TangDir + RadDir * RadialCorr).GetSafeNormal();
                PrefVel = OrbitVelDir * (MaxSpeed * 0.72f);
            }
            bGo = true;
        }
        else
        {
            // Wide realistic racetrack / circular combat air patrol orbit (OrbitR = 4600 UU)
            if (!bHasDroneOrbitCenter)
            {
                DroneOrbitCenter = FVector2D(static_cast<float>(MyLoc.X), static_cast<float>(MyLoc.Y));
                bHasDroneOrbitCenter = true;
            }
            constexpr float JetOrbitR = 4600.f;
            const FVector2D ClampedCenter(
                FMath::Clamp(static_cast<float>(DroneOrbitCenter.X), -16000.f, 16000.f),
                FMath::Clamp(static_cast<float>(DroneOrbitCenter.Y), -10000.f, 10000.f));
            const FVector2D FromCenter(static_cast<float>(MyLoc.X - ClampedCenter.X), static_cast<float>(MyLoc.Y - ClampedCenter.Y));
            const float CurR = static_cast<float>(FromCenter.Size());
            const FVector2D RadDir = (CurR > 50.f) ? (FromCenter / CurR) : FVector2D(1.f, 0.f);
            const FVector2D TangDir(-RadDir.Y * JetOrbitTurnSign, RadDir.X * JetOrbitTurnSign);
            const float RadialCorr = FMath::Clamp((JetOrbitR - CurR) / JetOrbitR, -0.65f, 0.65f);
            const FVector2D OrbitVelDir = (TangDir + RadDir * RadialCorr).GetSafeNormal();
            PrefVel = OrbitVelDir * (MaxSpeed * 0.72f);
            bGo = true;
        }
    }
    else if (bGo && MaxSpeed > 1.f)
    {
        FVector2D ToWP(static_cast<float>(ActiveWaypoint.X - MyLoc.X), static_cast<float>(ActiveWaypoint.Y - MyLoc.Y));
        const float D = static_cast<float>(ToWP.Size());
        const float ArrivalDist = FinalArriveR;
        if (D < ArrivalDist && (PathWaypoints.Num() <= 1 || PathWaypointIdx >= PathWaypoints.Num() - 1))
        {
            const bool bFinishedMove = (bHasMove && !AttackTarget.IsValid() && !bForceFireGround && !bForceFireEntity);
            if (bFinishedMove)
            {
                bHasMove = false;
                bPlayerRetreating = false;
            }
            bGo = false;
            const FVector ArrivalDir2D = (Goal - MyLoc).GetSafeNormal2D();
            PathWaypoints.Reset();
            PathWaypointIdx = 0;
            ResetPathProgressTracking();
            if (bFinishedMove && !AdvanceWaypointQueue() && !PendingGarrisonTarget.IsValid()
                && Def.Category == EWW3Category::Infantry && !bInDugout && !bInGarrison)
            {
                RefreshCoverStateAndSlots(true, ArrivalDir2D);
            }
        }
        else if (D > 1.f)
        {
            const float SlowFactor = (!bIsJet && !bIsSuicideDrone && PathWaypointIdx >= PathWaypoints.Num() - 1 && D < 320.f) ? FMath::Clamp(D / 320.f, 0.25f, 1.f) : 1.f;
            PrefVel = (ToWP / D) * (MaxSpeed * SlowFactor);
        }
    }
    else if (bIsDrone && MaxSpeed > 1.f && (bIsSuicideDrone || !bTestRange))
    {
        // Fixed-wing & kamikaze drones NEVER hover stationary — fly smooth loiter orbits (1400 UU for Shahed/FPV, 920 UU for UCAV)!
        if (!bIsSuicideDrone)
        {
            if (AWW3Entity* T = AttackTarget.Get(); T && T->IsAlive())
            {
                const FVector2D ToT(static_cast<float>(T->GetActorLocation().X - MyLoc.X), static_cast<float>(T->GetActorLocation().Y - MyLoc.Y));
                const float DistT = FMath::Max(1.f, static_cast<float>(ToT.Size()));
                const FVector2D DirT = ToT / DistT;
                DroneOrbitCenter = FVector2D(T->GetActorLocation().X, T->GetActorLocation().Y);
                bHasDroneOrbitCenter = true;
                constexpr float UcavOrbitR = 920.f;
                FVector2D SweptDir;
                if (DistT > UcavOrbitR)
                {
                    SweptDir = DirT;
                }
                else
                {
                    const FVector2D Tang(-DirT.Y, DirT.X);
                    SweptDir = (Tang * 0.85f + DirT * 0.22f).GetSafeNormal();
                }
                PrefVel = SweptDir * (MaxSpeed * 0.76f);
                bGo = true;
            }
        }
        if (!bGo)
        {
            if (!bHasDroneOrbitCenter)
            {
                DroneOrbitCenter = FVector2D(static_cast<float>(MyLoc.X), static_cast<float>(MyLoc.Y));
                bHasDroneOrbitCenter = true;
            }
            const float OrbitR = bIsSuicideDrone ? 1400.f : 920.f;
            const FVector2D ClampedCenter(
                FMath::Clamp(static_cast<float>(DroneOrbitCenter.X), -19500.f, 19500.f),
                FMath::Clamp(static_cast<float>(DroneOrbitCenter.Y), -13200.f, 13200.f));
            const FVector2D FromCenter(static_cast<float>(MyLoc.X - ClampedCenter.X), static_cast<float>(MyLoc.Y - ClampedCenter.Y));
            const float CurR = static_cast<float>(FromCenter.Size());
            const FVector2D RadDir = (CurR > 15.f) ? (FromCenter / CurR) : FVector2D(1.f, 0.f);
            const FVector2D TangDir(-RadDir.Y * JetOrbitTurnSign, RadDir.X * JetOrbitTurnSign);
            const float RadialCorr = FMath::Clamp((OrbitR - CurR) / OrbitR, -0.75f, 0.75f);
            const FVector2D OrbitVelDir = (TangDir + RadDir * RadialCorr).GetSafeNormal();
            PrefVel = OrbitVelDir * (MaxSpeed * (bIsSuicideDrone ? 0.72f : 0.66f));
            bGo = true;
        }
    }
    else if (bIsHeli && !bIsAirliftTransport && !bTestRange && !bTRDefendOrPassive && MaxSpeed > 1.f)
    {
        // Attack gunship gentle nose-locked hover-orbit / lateral strafe while engaging in combat range!
        AWW3Entity* HeliOrbitTarget = (bForceFireEntity && ForceFireTarget.IsValid() && ForceFireTarget->IsAlive())
            ? ForceFireTarget.Get()
            : AttackTarget.Get();
        if (HeliOrbitTarget && HeliOrbitTarget->IsAlive())
        {
            const FVector2D ToT(static_cast<float>(HeliOrbitTarget->GetActorLocation().X - MyLoc.X), static_cast<float>(HeliOrbitTarget->GetActorLocation().Y - MyLoc.Y));
            const float DistT = static_cast<float>(ToT.Size());
            const float IdealStandOff = FMath::Clamp(RangeUU() * 0.72f, 650.f, 2200.f);
            if (DistT > 120.f && DistT <= RangeUU() * 1.15f + HeliOrbitTarget->GetSelectRadius())
            {
                const FVector2D RadToTarget = ToT / DistT;
                const FVector2D StrafeDir(-RadToTarget.Y * JetOrbitTurnSign, RadToTarget.X * JetOrbitTurnSign);
                const float RadErr = FMath::Clamp((DistT - IdealStandOff) / FMath::Max(300.f, IdealStandOff), -0.45f, 0.45f);
                const FVector2D OrbitDir = (StrafeDir + RadToTarget * RadErr).GetSafeNormal();
                PrefVel = OrbitDir * (MaxSpeed * 0.28f);
                bGo = true;
            }
        }
    }
    else if (Def.Category == EWW3Category::Infantry && bHasPendingCoverSprint && !bInDugout && !bInGarrison && MaxSpeed > 1.f)
    {
        // Smooth sprint-into-cover anchor (eliminates 1-frame SetActorLocation cover teleport!)
        const FVector2D ToCov(static_cast<float>(PendingCoverAnchor.X - MyLoc.X), static_cast<float>(PendingCoverAnchor.Y - MyLoc.Y));
        const float CovDist = static_cast<float>(ToCov.Size());
        if (CovDist > 14.f)
        {
            const float SprintSpd = FMath::Clamp(CovDist * 4.5f, 80.f, MaxSpeed * 0.92f);
            PrefVel = (ToCov / CovDist) * SprintSpd;
            bGo = true;
        }
        else
        {
            const FRotator NextCovRot = FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, PendingCoverFaceYaw, 0.f), ClampedDt, 360.f);
            SetActorRotation(NextCovRot);
            if (FMath::Abs(FRotator::NormalizeAxis(static_cast<float>(NextCovRot.Yaw) - PendingCoverFaceYaw)) < 4.f)
            {
                bHasPendingCoverSprint = false;
            }
        }
    }

    // 4. Predictive RVO Steering + Static Obstacle Repulsion + Mass-Weighted Hard Non-Penetration + Idle Friendly Yielding
    // Skip RVO neighbor deflection during terminal kamikaze dive so swarm mates slam straight onto target!
    SelfState.bIsMoving = bGo;
    FVector2D HardPush = FVector2D::ZeroVector;
    FVector2D SteeredVel = PrefVel;
    if (PathSys && !(bIsSuicideDrone && bKamikazeDiving))
    {
        SteeredVel = PathSys->ComputeIntelligentSteering(SelfState, PrefVel, FMath::Max(MaxSpeed, 120.f), NavDom, NeighborsScratch, HardPush);
        if (NavDom != EWW3NavDomain::Aircraft && PathSys->IsGridBuilt() && bGo && MaxSpeed > 1.f)
        {
            const FVector2D ObsRepulse = PathSys->SampleObstacleRepulsion(
                FVector2D(static_cast<float>(MyLoc.X), static_cast<float>(MyLoc.Y)), NavDom, SelfAgentRadius);
            const float RepMagSq = static_cast<float>(ObsRepulse.SizeSquared());
            if (RepMagSq > 1e-4f)
            {
                const float RepMag = FMath::Sqrt(RepMagSq);
                const FVector2D RepVel = (RepMag <= 2.5f)
                    ? (ObsRepulse * (MaxSpeed * 0.65f))
                    : ObsRepulse.GetClampedToMaxSize(MaxSpeed * 0.75f);
                SteeredVel = (SteeredVel + RepVel).GetClampedToMaxSize(FMath::Max(MaxSpeed, 120.f));
            }
        }
        if (!bGo && !bInDugout && !IsBuilding() && !bForceFireGround && !bForceFireEntity
            && NavDom != EWW3NavDomain::Aircraft)
        {
            FVector2D YieldDir = FVector2D::ZeroVector;
            if (ComputeIdleFriendlyYieldDir(YieldDir))
            {
                // Allow engaged units in bridges/corridors to sidestep 160-240 UU laterally while continuing to fire!
                const float YieldSpeed = FMath::Clamp(Def.Speed * 5.0f, 110.f, 220.f);
                const FVector2D YieldStep = YieldDir * (YieldSpeed * ClampedDt);
                const FVector YieldCand(MyLoc.X + YieldStep.X, MyLoc.Y + YieldStep.Y, MyLoc.Z);
                if (!PathSys->IsGridBuilt() || PathSys->IsTraversable(YieldCand, NavDom))
                {
                    HardPush += YieldStep;
                }
            }
        }
    }

    // 5. Realistic Vehicle Traction, Ackermann Steering, Tracked Neutral-Steer & Reverse Gear / Naval / Aircraft / Infantry Dynamics
    const FRotator PrevRot = GetActorRotation();
    float NewYawDeg = static_cast<float>(PrevRot.Yaw);

    if (Def.Category == EWW3Category::Vehicle)
    {
        FVector2D Fwd2D(static_cast<float>(GetActorForwardVector().X), static_cast<float>(GetActorForwardVector().Y));
        Fwd2D = Fwd2D.GetSafeNormal();
        if (Fwd2D.IsNearlyZero()) Fwd2D = FVector2D(1.f, 0.f);
        FVector2D Right2D(-Fwd2D.Y, Fwd2D.X);

        float FwdSpeed = static_cast<float>(FVector2D::DotProduct(CurrentVel2D, Fwd2D));
        float LatSpeed = static_cast<float>(FVector2D::DotProduct(CurrentVel2D, Right2D));

        // Smart reverse gear kiting: reverse up to 3200 UU keeping thick front armor & main gun pointed at active threat!
        const FVector2D ToGoal2D(static_cast<float>(ActiveWaypoint.X - MyLoc.X), static_cast<float>(ActiveWaypoint.Y - MyLoc.Y));
        const float GoalDist = static_cast<float>(ToGoal2D.Size());
        const float GoalFwdDot = (GoalDist > 1.f) ? static_cast<float>(FVector2D::DotProduct(Fwd2D, ToGoal2D / GoalDist)) : 1.f;
        const FVector Fwd3D(Fwd2D.X, Fwd2D.Y, 0.f);
        const bool bRearClear = (!PathSys || !PathSys->IsGridBuilt()
            || PathSys->IsTraversable(MyLoc - Fwd3D * (VisualRadius + 120.f), NavDom));
        bool bThreatWithin3200 = false;
        if (AWW3Entity* ThreatT = AttackTarget.Get(); ThreatT && ThreatT->IsAlive())
        {
            bThreatWithin3200 = (FVector::DistSquared2D(MyLoc, ThreatT->GetActorLocation()) <= FMath::Square(3200.f));
        }
        else if (AWW3Entity* LastAtt = LastAttackerEntity.Get(); LastAtt && LastAtt->IsAlive() && LastDamageSourceTimer > 0.f)
        {
            bThreatWithin3200 = (FVector::DistSquared2D(MyLoc, LastAtt->GetActorLocation()) <= FMath::Square(3200.f));
        }
        const bool bShootScootRev = ((Stance == EWW3TacticalStance::ShootAndScoot || bWoundedAutoWithdrew) && ShootScootReverseTimer > 0.f && GoalFwdDot < 0.25f);
        if (!bGo || !bRearClear)
        {
            bReverseGearActive = false;
        }
        else if (bShootScootRev)
        {
            bReverseGearActive = true;
        }
        else if (!bReverseGearActive)
        {
            if ((bThreatWithin3200 && GoalFwdDot < -0.22f && GoalDist < 3200.f) || (GoalFwdDot < -0.28f && GoalDist < 3200.f))
            {
                bReverseGearActive = true;
            }
        }
        else
        {
            if (GoalFwdDot > 0.22f || GoalDist > 3600.f)
            {
                bReverseGearActive = false;
            }
        }
        const bool bReverseGear = bReverseGearActive;

        float WantFwdSpeed = 0.f;
        bool bUseEffectiveReverse = bReverseGear;
        if (static_cast<float>(SteeredVel.SizeSquared()) > 25.f)
        {
            const float WantYaw = bReverseGear
                ? FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(-SteeredVel.Y), static_cast<float>(-SteeredVel.X)))
                : FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(SteeredVel.Y), static_cast<float>(SteeredVel.X)));
            const float YawDiff = FRotator::NormalizeAxis(WantYaw - static_cast<float>(PrevRot.Yaw));
            const float AbsYawDiff = FMath::Abs(YawDiff);

            float EffectiveTurnRate = VehiclePhys.TurnRateDegSec;
            float ThrustScale = 1.0f;

            if (VehiclePhys.bTrackedNeutralTurn)
            {
                // Tracked neutral-steer: pivot in place cleanly, bleeding forward thrust during sharp turns (> 55 deg)
                ThrustScale = (AbsYawDiff > 55.f)
                    ? FMath::Clamp(1.f - (AbsYawDiff - 55.f) / 55.f, 0.f, 1.f)
                    : FMath::Clamp(1.f - (AbsYawDiff / 110.f) * 0.30f, 0.70f, 1.f);
                WheeledKTurnTimer = 0.f;
            }
            else
            {
                // Wheeled Ackermann minimum turn radius: keep realistic forward/reverse creep (>= 0.28f) and execute crisp short reverse K-turn when AbsYawDiff > 108 deg with clear ground behind!
                const bool bFrontBlocked = (PathSys && PathSys->IsGridBuilt()
                    && !PathSys->IsTraversable(MyLoc + Fwd3D * (VisualRadius + 80.f), NavDom));
                if (WheeledKTurnTimer > 0.f)
                {
                    WheeledKTurnTimer = FMath::Max(0.f, WheeledKTurnTimer - ClampedDt);
                    if (!bRearClear || AbsYawDiff < 62.f)
                    {
                        WheeledKTurnTimer = 0.f;
                    }
                }
                else if (!bReverseGear && bRearClear && (AbsYawDiff > 108.f || (AbsYawDiff > 72.f && bFrontBlocked)))
                {
                    WheeledKTurnTimer = 0.85f;
                    WheeledKTurnSign = (YawDiff >= 0.f) ? 1.f : -1.f;
                }

                if (WheeledKTurnTimer > 0.f && bRearClear)
                {
                    bUseEffectiveReverse = true;
                    EffectiveTurnRate = VehiclePhys.TurnRateDegSec * 0.72f;
                    ThrustScale = 0.34f;
                }
                else
                {
                    const float SpeedRatio = FMath::Clamp(FMath::Abs(FwdSpeed) / 120.f, 0.38f, 1.0f);
                    EffectiveTurnRate = VehiclePhys.TurnRateDegSec * SpeedRatio;
                    ThrustScale = FMath::Clamp(FMath::Cos(FMath::DegreesToRadians(FMath::Min(AbsYawDiff, 85.f))), 0.28f, 1.0f);
                }
            }

            const FRotator NextRot = FMath::RInterpConstantTo(PrevRot, FRotator(0.f, WantYaw, 0.f), ClampedDt, EffectiveTurnRate);
            NewYawDeg = static_cast<float>(NextRot.Yaw);
            SetActorRotation(NextRot);

            // Recompute basis after yaw step
            const float Rad = FMath::DegreesToRadians(NewYawDeg);
            Fwd2D = FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
            Right2D = FVector2D(-Fwd2D.Y, Fwd2D.X);

            const float SteerSpd = static_cast<float>(SteeredVel.Size());
            if (bUseEffectiveReverse)
            {
                const float RevSpd = (WheeledKTurnTimer > 0.f)
                    ? FMath::Clamp(MaxSpeed * 0.34f, 65.f, 160.f)
                    : FMath::Min(SteerSpd, MaxSpeed * 0.55f);
                WantFwdSpeed = -RevSpd;
            }
            else
            {
                WantFwdSpeed = FMath::Max(SteerSpd * ThrustScale, (!VehiclePhys.bTrackedNeutralTurn && AbsYawDiff > 20.f) ? (MaxSpeed * 0.28f) : 0.f);
            }
        }
        else
        {
            WheeledKTurnTimer = 0.f;
        }
        const float VehYawRateNow = FMath::Abs(FRotator::NormalizeAxis(NewYawDeg - static_cast<float>(PrevRot.Yaw))) / ClampedDt;
        const float RawTurnLoad = FMath::Clamp(VehYawRateNow / FMath::Max(25.f, VehiclePhys.TurnRateDegSec), 0.f, 1.f);
        LastNeutralTurnNorm = FMath::FInterpTo(LastNeutralTurnNorm, RawTurnLoad, ClampedDt, 8.f);

        // Slope grade resistance, authentic heavy diesel engine inertia & torque ramp (~0.42s heavy, ~0.15s light)
        const float SlopeGradeMult = FMath::Clamp(1.f - Suspension.TargetPitch * 0.016f, 0.65f, 1.15f);
        WantFwdSpeed = FMath::Clamp(WantFwdSpeed, -MaxSpeed * 0.55f, MaxSpeed * SlopeGradeMult);
        const bool bBraking = (FMath::Abs(WantFwdSpeed) < FMath::Abs(FwdSpeed)) || (WantFwdSpeed * FwdSpeed < 0.f);

        const float WantThrottle = (FMath::Abs(WantFwdSpeed) > 8.f && !bBraking)
            ? FMath::Clamp(FMath::Abs(WantFwdSpeed) / FMath::Max(60.f, MaxSpeed), 0.25f, 1.0f)
            : 0.f;
        const bool bLightVeh = (Def.Cls == TEXT("jeep") || Def.Cls == TEXT("atgm") || Def.Cls == TEXT("raidlead") || VehiclePhys.MassTons <= 6.f);
        const float SpoolSec = (VehiclePhys.MassTons >= 25.f)
            ? 0.42f
            : (bLightVeh ? 0.15f : FMath::Lerp(0.15f, 0.42f, FMath::Clamp((VehiclePhys.MassTons - 4.f) / 21.f, 0.f, 1.f)));
        const float ThrottleRate = (WantThrottle >= EngineThrottle) ? (1.f / SpoolSec) : (1.f / (SpoolSec * 0.72f));
        EngineThrottle = FMath::FInterpConstantTo(EngineThrottle, WantThrottle, ClampedDt, ThrottleRate);

        const float TorqueFactor = FMath::Lerp(0.18f, 1.0f, EngineThrottle * EngineThrottle);
        const float EffectiveAccel = bBraking ? VehiclePhys.MaxBrakeUU : (VehiclePhys.MaxAccelUU * TorqueFactor);
        FwdSpeed = FMath::FInterpConstantTo(FwdSpeed, WantFwdSpeed, ClampedDt, EffectiveAccel);

        // Strong lateral grip damping — vehicles NEVER strafe sideways like hovercraft!
        LatSpeed = FMath::FInterpTo(LatSpeed, 0.f, ClampedDt, VehiclePhys.LateralGrip * 2.5f);
        CurrentVel2D = Fwd2D * FwdSpeed + Right2D * LatSpeed;
    }
    else if (Def.Category == EWW3Category::Naval)
    {
        // Heavy naval inertia & slow rudder turning
        CurrentVel2D = FMath::Vector2DInterpTo(CurrentVel2D, SteeredVel, ClampedDt, 1.4f);
        if (CurrentVel2D.SizeSquared() > 225.f)
        {
            const float WantYaw = FMath::RadiansToDegrees(FMath::Atan2(CurrentVel2D.Y, CurrentVel2D.X));
            const float NavalTurnRate = Def.bAircraftCarrier ? 24.f : (Def.Key == TEXT("ship") ? 30.f : 40.f);
            const FRotator NextRot = FMath::RInterpConstantTo(PrevRot, FRotator(0.f, WantYaw, 0.f), ClampedDt, NavalTurnRate);
            NewYawDeg = NextRot.Yaw;
            SetActorRotation(NextRot);
        }
    }
    else if (Def.Category == EWW3Category::Aircraft)
    {
        const float AirInterp = bIsJet ? 2.8f : ((bIsSuicideDrone && bKamikazeDiving) ? 5.5f : (bIsDrone ? 3.2f : 3.8f));
        CurrentVel2D = FMath::Vector2DInterpTo(CurrentVel2D, SteeredVel, ClampedDt, AirInterp);
        // Enforce realistic minimum forward airspeed on fixed-wing fighter jets (>= 0.55*MaxSpeed) & suicide drones (>= 0.50*MaxSpeed)
        if ((bIsJet || bIsSuicideDrone) && MaxSpeed > 1.f)
        {
            const float MinAirSpeed = MaxSpeed * (bIsJet ? 0.55f : 0.50f);
            const float CurSpd = CurrentVel2D.Size();
            if (CurSpd < MinAirSpeed)
            {
                const FVector2D ForwardFallback = (CurSpd > 10.f)
                    ? (CurrentVel2D / CurSpd)
                    : FVector2D(GetActorForwardVector().X, GetActorForwardVector().Y).GetSafeNormal();
                CurrentVel2D = (ForwardFallback.IsNearlyZero() ? FVector2D(1.f, 0.f) : ForwardFallback) * MinAirSpeed;
            }
        }
        // Nose-locked strafe for attacking gunship helicopters (keep nose aimed at AttackTarget while strafing/backpedaling!)
        AWW3Entity* HeliLockTarget = (bForceFireEntity && ForceFireTarget.IsValid() && ForceFireTarget->IsAlive())
            ? ForceFireTarget.Get()
            : AttackTarget.Get();
        const bool bHeliNoseLock = bIsHeli && !bIsAirliftTransport && HeliLockTarget && HeliLockTarget->IsAlive()
            && (static_cast<float>(FVector::Dist2D(HeliLockTarget->GetActorLocation(), MyLoc)) <= RangeUU() * 1.15f + HeliLockTarget->GetSelectRadius());
        if (bHeliNoseLock)
        {
            const FVector ToLock = (HeliLockTarget->GetActorLocation() - MyLoc).GetSafeNormal2D();
            if (!ToLock.IsNearlyZero())
            {
                const float WantYaw = static_cast<float>(ToLock.Rotation().Yaw);
                const FRotator NextRot = FMath::RInterpConstantTo(PrevRot, FRotator(0.f, WantYaw, 0.f), ClampedDt, 118.f);
                NewYawDeg = static_cast<float>(NextRot.Yaw);
                SetActorRotation(NextRot);
            }
        }
        else if (CurrentVel2D.SizeSquared() > 144.f)
        {
            const float WantYaw = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(CurrentVel2D.Y), static_cast<float>(CurrentVel2D.X)));
            const float AirTurnRate = bIsJet ? 52.f : ((bIsSuicideDrone && bKamikazeDiving) ? 175.f : (bIsDrone ? 115.f : 138.f));
            const FRotator NextRot = FMath::RInterpConstantTo(PrevRot, FRotator(0.f, WantYaw, 0.f), ClampedDt, AirTurnRate);
            NewYawDeg = static_cast<float>(NextRot.Yaw);
            SetActorRotation(NextRot);
        }

        // Compute aerodynamic BankAngle & Pitch ONCE per tick from actual YawRate, lateral strafe accel & flight phase (zero fighting!)
        // Fighter jets bank proportionally up to +/-42 deg; gunships bank into lateral strafes; diving kamikaze drones roll gently into turns!
        const float ActualYawRate = FRotator::NormalizeAxis(NewYawDeg - static_cast<float>(PrevRot.Yaw)) / ClampedDt;
        const float MaxBank = bIsJet ? 42.f : ((bIsSuicideDrone && bKamikazeDiving) ? 26.f : (bIsDrone ? 36.f : 24.f));
        const float BankGain = bIsJet ? 0.85f : ((bIsSuicideDrone && bKamikazeDiving) ? 0.28f : (bIsDrone ? 0.42f : 0.22f));
        float TargetBank = FMath::Clamp(ActualYawRate * BankGain, -MaxBank, MaxBank);
        if (Def.Key == TEXT("ac130"))
        {
            TargetBank = -26.f; // Left-hand pylon turn broadside bank
        }

        const float FwdSpeedNorm = FMath::Clamp(static_cast<float>(CurrentVel2D.Size()) / FMath::Max(200.f, MaxSpeed), 0.f, 1.f);
        float TargetAirPitch = 0.f;
        float TargetDiveAltOffset = 0.f;
        bool bJetAttackPass = false;
        float JetAttackDist = 99999.f;
        if (bIsHeli)
        {
            // Longitudinal & lateral acceleration along helicopter axes -> cyclic nose-down dive, braking flare, AND lateral-strafe roll bank!
            const float RadYaw = FMath::DegreesToRadians(NewYawDeg);
            const FVector2D HeliFwd2D(FMath::Cos(RadYaw), FMath::Sin(RadYaw));
            const FVector2D HeliRight2D(-HeliFwd2D.Y, HeliFwd2D.X);
            const float CurHeliFwdSpeed = static_cast<float>(FVector2D::DotProduct(CurrentVel2D, HeliFwd2D));
            const float CurHeliRightSpeed = static_cast<float>(FVector2D::DotProduct(CurrentVel2D, HeliRight2D));
            const float HeliFwdAccel = (CurHeliFwdSpeed - HeliLastFwdSpeed) / ClampedDt;
            const float HeliLatAccel = (CurHeliRightSpeed - HeliLastRightSpeed) / ClampedDt;
            HeliLastFwdSpeed = CurHeliFwdSpeed;
            HeliLastRightSpeed = CurHeliRightSpeed;

            const float StrafeBank = FMath::Clamp(CurHeliRightSpeed * 0.032f + HeliLatAccel * 0.018f, -22.f, 22.f);
            TargetBank = FMath::Clamp(TargetBank + StrafeBank, -MaxBank, MaxBank);

            const float CruisePitch = (FMath::Abs(CurHeliFwdSpeed) > 25.f)
                ? FMath::Clamp(-CurHeliFwdSpeed / FMath::Max(200.f, MaxSpeed) * 10.5f, -11.5f, 9.5f)
                : (FMath::Sin(TimeSec * 1.1f + UnitPhase) * 0.9f);

            if (HeliFwdAccel > 40.f)
            {
                const float AccelT = FMath::Clamp((HeliFwdAccel - 40.f) / 480.f, 0.f, 1.f);
                TargetAirPitch = FMath::Lerp(-10.0f, -14.0f, AccelT);
            }
            else if (HeliFwdAccel < -40.f)
            {
                const float BrakeT = FMath::Clamp((-HeliFwdAccel - 40.f) / 480.f, 0.f, 1.f);
                TargetAirPitch = FMath::Lerp(10.0f, 15.0f, BrakeT);
            }
            else
            {
                TargetAirPitch = CruisePitch;
            }
        }
        else if (bIsSuicideDrone && bKamikazeDiving && bHasSuicideDiveTarget)
        {
            // Authentic Shahed-136 / FPV terminal kamikaze dive: nose pitched sharply down (-35 to -55 deg)
            // descending smoothly from cruise altitude all the way down to TargetLoc.Z + 40 UU!
            const float DiveDist2D = FVector::Dist2D(SuicideDiveTargetPos, MyLoc);
            const float ContactR = SuicideDiveTargetRadius + 115.f;
            const float DiveT = FMath::Clamp(1.f - (DiveDist2D / 3200.f), 0.f, 1.f);
            TargetAirPitch = FMath::Lerp(-35.f, -55.f, DiveT);

            const float AltDiveT = FMath::Clamp(1.f - FMath::Max(0.f, DiveDist2D - ContactR) / FMath::Max(200.f, 3200.f - ContactR), 0.f, 1.f);
            const float TargetImpactZ = static_cast<float>(SuicideDiveTargetPos.Z) + 40.f;
            TargetDiveAltOffset = FMath::Lerp(0.f, TargetImpactZ - BaseZ, FMath::Pow(AltDiveT, 0.85f));
        }
        else if (bIsDrone && DroneDiveAltitudeOffset < -45.f)
        {
            // Carrier rail-launch climbout: pitch nose up cleanly as drone climbs to cruise altitude!
            TargetAirPitch = FMath::Clamp((-DroneDiveAltitudeOffset / 600.f) * 20.f, 4.f, 22.f);
            TargetDiveAltOffset = 0.f;
        }
        else if (bIsJet || bIsDrone)
        {
            bool bAttackPass = false;
            if (bForceFireGround)
            {
                const FVector ToT = (ForceFireLocation - MyLoc).GetSafeNormal2D();
                bAttackPass = FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToT) > 0.35f;
                JetAttackDist = static_cast<float>(FVector::Dist2D(ForceFireLocation, MyLoc));
            }
            else if (AWW3Entity* T = (bForceFireEntity && ForceFireTarget.IsValid() && ForceFireTarget->IsAlive()) ? ForceFireTarget.Get() : AttackTarget.Get(); T && T->IsAlive())
            {
                const FVector ToT = (T->GetActorLocation() - MyLoc).GetSafeNormal2D();
                bAttackPass = FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToT) > 0.35f;
                JetAttackDist = static_cast<float>(FVector::Dist2D(T->GetActorLocation(), MyLoc));
            }
            bJetAttackPass = bIsJet && bAttackPass && (JetBreakawayTimer <= 0.f);
            if (bIsJet)
            {
                if (JetBreakawayTimer > 1.2f)
                {
                    TargetAirPitch = 6.5f; // Climbing banked breakaway after ordnance release
                }
                else
                {
                    TargetAirPitch = bAttackPass ? -8.f : -1.5f;
                }
            }
            else
            {
                TargetAirPitch = bAttackPass ? -12.f : -5.f;
            }
        }
        BankAngle = FMath::FInterpTo(BankAngle, TargetBank, ClampedDt, bIsDrone ? 5.2f : 4.6f);
        const float DiveAltInterp = (bIsSuicideDrone && bKamikazeDiving) ? 11.f : ((DroneDiveAltitudeOffset < -45.f) ? 1.8f : 3.2f);
        DroneDiveAltitudeOffset = FMath::FInterpTo(DroneDiveAltitudeOffset, TargetDiveAltOffset, ClampedDt, DiveAltInterp);
        AircraftPitchDeg = FMath::FInterpTo(AircraftPitchDeg, TargetAirPitch, ClampedDt, (bIsSuicideDrone && bKamikazeDiving) ? 6.5f : (bIsHeli ? 4.4f : 4.2f));
        if (bIsJet)
        {
            if (JetFlybyCooldown > 0.f)
            {
                JetFlybyCooldown = FMath::Max(0.f, JetFlybyCooldown - ClampedDt);
            }
            const float JetAirSpeedNorm = FMath::Clamp(static_cast<float>(CurrentVel2D.Size()) / FMath::Max(250.f, MaxSpeed), 0.45f, 1.25f);
            const bool bFullAfterburner = bJetAttackPass
                || (JetBreakawayTimer > 0.f)
                || (FMath::Abs(BankAngle) > 20.f)
                || (AircraftPitchDeg > 3.5f);
            if (JetAfterburnerComp)
            {
                UpdateJetAfterburnerPlumes(TimeSec, JetAirSpeedNorm, bFullAfterburner);
            }

            // Fighter Jet engine loop audio modulation & sonic attack-pass flyby!
            if (W && FApp::CanEverRender())
            {
                if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                {
                    if (!JetEngineAudioComp)
                    {
                        JetEngineAudioComp = Aud->SpawnJetEngineLoop(RootComponent);
                    }
                    if (JetEngineAudioComp && IsValid(JetEngineAudioComp))
                    {
                        const float BurnerLoad = bFullAfterburner ? 1.0f : FMath::Clamp(JetAirSpeedNorm * 0.65f, 0.35f, 0.78f);
                        JetEngineAudioComp->SetVolumeMultiplier((!IsHidden() && IsAlive()) ? FMath::Lerp(0.32f, 0.92f, BurnerLoad) : 0.001f);
                        JetEngineAudioComp->SetPitchMultiplier(FMath::Lerp(0.84f, 1.24f, BurnerLoad));
                    }
                    if (bJetAttackPass && JetAttackDist <= 3800.f && JetFlybyCooldown <= 0.f)
                    {
                        Aud->PlayJetFlybySonic(MyLoc);
                        JetFlybyCooldown = 7.5f;
                    }
                }
            }

            // Crisp translucent white wingtip condensation trails during hard turns (|BankAngle| > 18 deg)!
            if (FMath::Abs(BankAngle) > 18.f && ModelPivot && W && FApp::CanEverRender())
            {
                JetVaporPuffAccum += ClampedDt;
                if (JetVaporPuffAccum >= 0.045f)
                {
                    JetVaporPuffAccum = FMath::Fmod(JetVaporPuffAccum, 0.045f);
                    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
                    {
                        const FTransform WingXf = ModelPivot->GetComponentTransform();
                        const float WingHalfSpan = FMath::Clamp(VisualRadius * 0.72f, 340.f, 560.f);
                        const float WingAftX = -VisualRadius * 0.22f;
                        const FVector LeftTip = WingXf.TransformPosition(FVector(WingAftX, -WingHalfSpan, 8.f));
                        const FVector RightTip = WingXf.TransformPosition(FVector(WingAftX, WingHalfSpan, 8.f));
                        const float TurnT = FMath::Clamp((FMath::Abs(BankAngle) - 18.f) / 24.f, 0.25f, 1.0f);
                        const float VaporSize = FMath::Lerp(22.f, 38.f, TurnT);
                        const float VaporLife = FMath::Lerp(0.45f, 0.85f, TurnT);
                        VfxDir->SpawnAerodynamicVaporPuff(LeftTip, VaporSize, VaporLife);
                        VfxDir->SpawnAerodynamicVaporPuff(RightTip, VaporSize, VaporLife);
                    }
                }
            }
            else
            {
                JetVaporPuffAccum = 0.f;
            }
        }
    }
    else
    {
        // Responsive infantry locomotion + strafe/backpedal facing while engaging targets in combat range!
        CurrentVel2D = FMath::Vector2DInterpTo(CurrentVel2D, SteeredVel, ClampedDt, 14.f);
        AWW3Entity* InfAimT = AttackTarget.Get();
        const float InfSpdSq = static_cast<float>(CurrentVel2D.SizeSquared());
        const bool bStrafeWhileFiring = (Def.Category == EWW3Category::Infantry)
            && !bPlayerRetreating && !IsRouting()
            && InfAimT && InfAimT->IsAlive()
            && (static_cast<float>(FVector::Dist2D(InfAimT->GetActorLocation(), MyLoc)) <= RangeUU() * 1.15f + InfAimT->GetSelectRadius())
            && (InfSpdSq <= FMath::Square(MaxSpeed * 0.90f));
        if (bStrafeWhileFiring)
        {
            const FVector ToFoe = (InfAimT->GetActorLocation() - MyLoc).GetSafeNormal2D();
            if (!ToFoe.IsNearlyZero())
            {
                const float WantYaw = static_cast<float>(ToFoe.Rotation().Yaw);
                const FRotator NextRot = FMath::RInterpConstantTo(PrevRot, FRotator(0.f, WantYaw, 0.f), ClampedDt, 420.f);
                NewYawDeg = static_cast<float>(NextRot.Yaw);
                SetActorRotation(NextRot);
            }
        }
        else if (bHasPendingCoverSprint && static_cast<float>(FVector::DistSquared2D(PendingCoverAnchor, MyLoc)) <= FMath::Square(24.f))
        {
            const FRotator NextRot = FMath::RInterpConstantTo(PrevRot, FRotator(0.f, PendingCoverFaceYaw, 0.f), ClampedDt, 360.f);
            NewYawDeg = static_cast<float>(NextRot.Yaw);
            SetActorRotation(NextRot);
        }
        else if (InfSpdSq > 324.f)
        {
            const float WantYaw = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(CurrentVel2D.Y), static_cast<float>(CurrentVel2D.X)));
            const FRotator NextRot = FMath::RInterpConstantTo(PrevRot, FRotator(0.f, WantYaw, 0.f), ClampedDt, 480.f);
            NewYawDeg = static_cast<float>(NextRot.Yaw);
            SetActorRotation(NextRot);
        }
    }

    if (CurrentVel2D.SizeSquared() > 324.f)
    {
        bIsCurrentlyMoving = true;
        if (W) LastMoveTimeSec = W->GetTimeSeconds();
    }

    // 6. Integrate position + strict Bridge Guardrail & Shoreline Containment
    FVector Loc = MyLoc;
    Loc.X = FMath::Clamp(Loc.X + CurrentVel2D.X * ClampedDt + HardPush.X, -21600.f, 21600.f);
    Loc.Y = FMath::Clamp(Loc.Y + CurrentVel2D.Y * ClampedDt + HardPush.Y, -15200.f, 15200.f);

    bool bOnBridge = false;
    if (PathSys && PathSys->IsGridBuilt() && NavDom != EWW3NavDomain::Aircraft)
    {
        PathSys->ClampPositionToBridgeOrLand(Loc, VisualRadius * 0.82f, NavDom, bOnBridge);
    }

    // 7. Continuous Terrain-Only 4-Point Ground Suspension Solver + Bridge Ramp Pitch Alignment (zero per-frame raycasts when NavGrid built!)
    if (Def.Category == EWW3Category::Vehicle && PhysSys)
    {
        float AvgZ = BaseZ;
        float SPitch = TerrainPitch;
        float SRoll = TerrainRoll;
        bool bSampledPlane = false;

        // Primary: continuous per-tick O(1) bilinear heightfield sampling at all 4 wheel corners + surface normal
        if (PathSys && PathSys->IsGridBuilt())
        {
            const FVector Fwd2 = GetActorForwardVector().GetSafeNormal2D();
            const FVector Rgt2 = GetActorRightVector().GetSafeNormal2D();
            const float HL = FMath::Max(80.f, VehiclePhys.HalfLengthUU);
            const float HW = FMath::Max(55.f, VehiclePhys.HalfWidthUU);
            const float ZFL = PathSys->SampleTerrainHeightZ(Loc + Fwd2 * HL - Rgt2 * HW, true);
            const float ZFR = PathSys->SampleTerrainHeightZ(Loc + Fwd2 * HL + Rgt2 * HW, true);
            const float ZRL = PathSys->SampleTerrainHeightZ(Loc - Fwd2 * HL - Rgt2 * HW, true);
            const float ZRR = PathSys->SampleTerrainHeightZ(Loc - Fwd2 * HL + Rgt2 * HW, true);
            const float FrontZ = 0.5f * (ZFL + ZFR);
            const float RearZ  = 0.5f * (ZRL + ZRR);
            const float LeftZ  = 0.5f * (ZFL + ZRL);
            const float RightZ = 0.5f * (ZFR + ZRR);
            AvgZ   = 0.25f * (ZFL + ZFR + ZRL + ZRR);
            SPitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(FrontZ - RearZ, HL * 2.f)), -16.f, 16.f);
            SRoll  = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(LeftZ - RightZ, HW * 2.f)), -14.f, 14.f);
            float CenterZ = AvgZ;
            FVector SurfNormal = FVector::UpVector;
            if (PathSys->SampleTerrainHeightAndNormal(static_cast<float>(Loc.X), static_cast<float>(Loc.Y), CenterZ, SurfNormal))
            {
                const float NormPitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-static_cast<float>(FVector::DotProduct(SurfNormal, Fwd2)), -0.5f, 0.5f))), -16.f, 16.f);
                const float NormRoll  = FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(FVector::DotProduct(SurfNormal, Rgt2)), -0.5f, 0.5f))), -14.f, 14.f);
                SPitch = FMath::Lerp(SPitch, NormPitch, 0.25f);
                SRoll  = FMath::Lerp(SRoll, NormRoll, 0.25f);
            }
            bSampledPlane = true;
        }
        else
        {
            GroundTraceTimer -= Dt;
            if (GroundTraceTimer <= 0.f)
            {
                GroundTraceTimer = 0.055f;
                if (PhysSys->Sample4PointTerrainPlane(Loc, GetActorForwardVector(), GetActorRightVector(),
                    VehiclePhys.HalfLengthUU, VehiclePhys.HalfWidthUU, this, AvgZ, SPitch, SRoll))
                {
                    SPitch = FMath::Clamp(SPitch, -16.f, 16.f);
                    SRoll  = FMath::Clamp(SRoll, -14.f, 14.f);
                    bSampledPlane = true;
                }
            }
        }

        if (bSampledPlane)
        {
            TerrainPitch = FMath::FInterpTo(TerrainPitch, FMath::Clamp(SPitch, -16.f, 16.f), ClampedDt, 12.f);
            TerrainRoll  = FMath::FInterpTo(TerrainRoll, FMath::Clamp(SRoll, -14.f, 14.f), ClampedDt, 12.f);
            Suspension.GroundZ = bOnBridge ? FMath::Max(AvgZ, static_cast<float>(Loc.Z)) : AvgZ;
            // Keep smooth longitudinal ramp pitch on bridge approaches (do NOT hard-zero pitch on bOnBridge!)
            Suspension.TargetPitch = TerrainPitch;
            Suspension.TargetRoll  = bOnBridge ? (TerrainRoll * 0.25f) : TerrainRoll;
        }
        BaseZ = FMath::FInterpTo(BaseZ, Suspension.GroundZ, ClampedDt, 14.f);
        Loc.Z = BaseZ;

        const FVector2D Fwd2D(static_cast<float>(GetActorForwardVector().X), static_cast<float>(GetActorForwardVector().Y));
        const float CurFwdSpeed = static_cast<float>(FVector2D::DotProduct(CurrentVel2D, Fwd2D.GetSafeNormal()));
        const float FwdAccel = (CurFwdSpeed - LastForwardSpeed) / ClampedDt;
        LastForwardSpeed = CurFwdSpeed;

        const float YawRate = FRotator::NormalizeAxis(NewYawDeg - LastYawDeg) / ClampedDt;
        LastYawDeg = NewYawDeg;

        Suspension.bOnBridge = bOnBridge;
        UWW3PhysicsSubsystem::StepSuspension(Suspension, VehiclePhys, FwdAccel, YawRate, static_cast<float>(CurrentVel2D.Size()), ClampedDt, FMath::Max(180.f, MaxSpeed), bOnBridge);
    }
    else if (Def.Category == EWW3Category::Naval)
    {
        if (IsSubmarineUnit())
        {
            // Realistic submarine submerge/surface depth: deep stealth (-135) while cruising, periscope (-80) when firing!
            const bool bSubEngaging = (LastFireTime >= 0.f && (TimeSec - LastFireTime) <= 6.0f)
                || (AttackTarget.IsValid() && AttackTarget->IsAlive() && FVector::Dist2D(Loc, AttackTarget->GetActorLocation()) <= RangeUU() * 1.05f);
            const float TargetSubZ = bSubEngaging ? -80.f : -135.f;
            SubCurrentDepthZ = FMath::FInterpTo(SubCurrentDepthZ, TargetSubZ, ClampedDt, 1.5f);
            BaseZ = SubCurrentDepthZ;
            Loc.Z = BaseZ + FMath::Sin(TimeSec * 0.85f + UnitPhase) * 2.5f;
        }
        else
        {
            // Lock Naval surface units to sea surface Z = -65 UU with slow realistic buoyancy bob (NEVER raycast down to seabed!)
            BaseZ = -65.f;
            Loc.Z = BaseZ + FMath::Sin(TimeSec * 1.15f + UnitPhase) * 5.0f;
        }
    }
    else if (Def.Category == EWW3Category::Aircraft)
    {
        // Helicopter smooth terrain-following AGL (never clip through hills or mountain ridges!)
        if (bIsHeli && PathSys && PathSys->IsGridBuilt())
        {
            const float TargetZ = PathSys->SampleTerrainHeightZ(Loc, true) + HeliCruiseAGL;
            BaseZ = FMath::FInterpTo(BaseZ, TargetZ, ClampedDt, 2.4f);
        }
        else if (Def.Key == TEXT("ac130") && PathSys && PathSys->IsGridBuilt())
        {
            const float TargetZ = PathSys->SampleTerrainHeightZ(Loc, true) + 950.f;
            BaseZ = FMath::FInterpTo(BaseZ, TargetZ, ClampedDt, 1.8f);
        }
        // Unique per-unit hover/bob phase + smooth kamikaze dive descent all the way to TargetLoc.Z + 40 UU!
        const float BobAmp = (bIsSuicideDrone && bKamikazeDiving) ? 2.f : (bIsJet ? 16.f : (bIsDrone ? 14.f : 22.f));
        Loc.Z = BaseZ + DroneDiveAltitudeOffset + FMath::Sin(TimeSec * 1.65f + UnitPhase) * BobAmp;
    }
    else
    {
        GroundTraceTimer -= Dt;
        if (GroundTraceTimer <= 0.f && W)
        {
            GroundTraceTimer = 0.08f;
            float SampleZ = BaseZ;
            FVector DummyNorm = FVector::UpVector;
            if (SampleTerrainHeightAndSlopeFast(PathSys, static_cast<float>(Loc.X), static_cast<float>(Loc.Y), SampleZ, DummyNorm, true))
            {
                BaseZ = FMath::FInterpTo(BaseZ, bOnBridge ? FMath::Max(SampleZ, static_cast<float>(Loc.Z)) : SampleZ, ClampedDt, 14.f);
            }
            else
            {
                FHitResult GHit;
                FCollisionQueryParams GQ(SCENE_QUERY_STAT(WW3MoveGround), false);
                GQ.AddIgnoredActor(this);
                if (W->LineTraceSingleByObjectType(GHit, FVector(Loc.X, Loc.Y, 4500.f), FVector(Loc.X, Loc.Y, -2000.f), FCollisionObjectQueryParams(ECC_WorldStatic), GQ))
                {
                    BaseZ = FMath::FInterpTo(BaseZ, bOnBridge ? FMath::Max((float)GHit.ImpactPoint.Z, (float)Loc.Z) : (float)GHit.ImpactPoint.Z, ClampedDt, 14.f);
                }
            }
        }
        Loc.Z = BaseZ;
    }

    SetActorLocation(Loc);

    // Post-step tunnel-proof contact detonation check for kamikaze drones (<= TargetRadius + 115 UU)
    if (bIsSuicideDrone && bHasSuicideDiveTarget)
    {
        const float ContactR = SuicideDiveTargetRadius + 115.f;
        const FVector2D SegA(static_cast<float>(MyLoc.X), static_cast<float>(MyLoc.Y));
        const FVector2D SegB(static_cast<float>(Loc.X), static_cast<float>(Loc.Y));
        const FVector2D PtT(static_cast<float>(SuicideDiveTargetPos.X), static_cast<float>(SuicideDiveTargetPos.Y));
        const FVector2D AB = SegB - SegA;
        const float ABLenSq = static_cast<float>(AB.SizeSquared());
        const float SegT = (ABLenSq > 1.f) ? FMath::Clamp(static_cast<float>(FVector2D::DotProduct(PtT - SegA, AB)) / ABLenSq, 0.f, 1.f) : 1.f;
        const FVector2D Closest2D = SegA + AB * SegT;
        if (static_cast<float>(FVector2D::DistSquared(Closest2D, PtT)) <= FMath::Square(ContactR))
        {
            const FVector ImpactLoc(SuicideDiveTargetPos.X, SuicideDiveTargetPos.Y, SuicideDiveTargetPos.Z + 40.f);
            SetActorLocation(ImpactLoc);
            DetonateKamikaze(ImpactLoc, SuicideDiveTargetEnt);
            return;
        }
    }

    // Persistent weathered tank & wheeled vehicle track ruts on dirt/sand every ~1.5 m (150 cm) traveled
    if (Def.Category == EWW3Category::Vehicle && NavDom == EWW3NavDomain::GroundVehicle && bIsCurrentlyMoving && GM)
    {
        if (!bHasLastTrackMarkPos || bOnBridge)
        {
            LastTrackMarkPos = Loc;
            bHasLastTrackMarkPos = true;
        }
        else if (FVector::DistSquared2D(Loc, LastTrackMarkPos) >= FMath::Square(140.f))
        {
            const float TrackWidthUU = (bResolvedCohVehicle && CohTrackHalfGaugeCm > 30.f)
                ? (CohTrackHalfGaugeCm * 2.15f)
                : (bResolvedCohVehicle ? FMath::Clamp(VisualRadius * 0.96f, 165.f, 340.f) : (VisualRadius * 0.92f));
            GM->SpawnTrackMark(Loc, static_cast<float>(GetActorRotation().Yaw), TrackWidthUU);
            LastTrackMarkPos = Loc;
        }
    }

    // 8. Progress-Based Stuck Recovery (catches BOTH standstill AND back-and-forth oscillation!)
    if (bGo && !bPinned && !bVehImmobilized && MaxSpeed > 1.f && NavDom != EWW3NavDomain::Aircraft)
    {
        const bool bOnIntermediateWP = (PathWaypoints.Num() > 1 && PathWaypointIdx < PathWaypoints.Num() - 1);
        const FVector& ProgressTarget = bOnIntermediateWP ? ActiveWaypoint : Goal;
        const float CurTrackedDist = static_cast<float>(FVector::Dist2D(Loc, ProgressTarget));

        if (BestGoalDist > 1e20f)
        {
            BestGoalDist = CurTrackedDist;
            NoProgressTimer = 0.f;
            StuckEscalation = 0;
        }
        else if (CurTrackedDist + 45.f <= BestGoalDist)
        {
            BestGoalDist = CurTrackedDist;
            NoProgressTimer = 0.f;
            StuckEscalation = 0;
        }
        else
        {
            NoProgressTimer += ClampedDt;
            if (StuckEscalation == 0 && NoProgressTimer >= 1.1f)
            {
                // Escalation 1: Stamp congestion & replan preserving bLastAvoidThreat
                StuckEscalation = 1;
                if (PathSys)
                {
                    PathSys->StampTemporaryCongestion(Loc, FMath::Max(320.f, SelfAgentRadius * 2.0f), 3.5f);
                }
                RequestPathTo(Goal, bLastAvoidThreat);
            }
            else if (StuckEscalation == 1 && NoProgressTimer >= 2.2f)
            {
                // Escalation 2: Declare clean arrival if within 550 UU of MoveTarget; else nudge orthogonally toward open clearance + replan
                StuckEscalation = 2;
                const bool bCanDeclareArrival = (bHasMove && !bExplicitAttackOrder && !AttackTarget.IsValid()
                    && !bForceFireGround && !bForceFireEntity
                    && static_cast<float>(FVector::Dist2D(Loc, MoveTarget)) <= 550.f);
                if (bCanDeclareArrival)
                {
                    const FVector ArrivalDir2D = (MoveTarget - Loc).GetSafeNormal2D();
                    bHasMove = false;
                    bPlayerRetreating = false;
                    PathWaypoints.Reset();
                    PathWaypointIdx = 0;
                    ResetPathProgressTracking();
                    if (!AdvanceWaypointQueue() && !PendingGarrisonTarget.IsValid()
                        && Def.Category == EWW3Category::Infantry && !bInDugout && !bInGarrison)
                    {
                        RefreshCoverStateAndSlots(true, ArrivalDir2D);
                    }
                }
                else
                {
                    FVector2D NudgeDir = FVector2D::ZeroVector;
                    if (PathSys && PathSys->IsGridBuilt())
                    {
                        NudgeDir = PathSys->SampleObstacleRepulsion(
                            FVector2D(static_cast<float>(Loc.X), static_cast<float>(Loc.Y)), NavDom, SelfAgentRadius);
                    }
                    if (static_cast<float>(NudgeDir.SizeSquared()) < 1e-4f)
                    {
                        const FVector2D ToGoal2D(static_cast<float>(Goal.X - Loc.X), static_cast<float>(Goal.Y - Loc.Y));
                        const FVector2D DirG = ToGoal2D.GetSafeNormal();
                        const float SideSign = (((UniqueEntityId != 0u ? UniqueEntityId : GetUniqueID()) & 1u) == 0u) ? 1.f : -1.f;
                        NudgeDir = DirG.IsNearlyZero() ? FVector2D(SideSign, 0.f) : FVector2D(-DirG.Y * SideSign, DirG.X * SideSign);
                    }
                    else
                    {
                        NudgeDir = NudgeDir.GetSafeNormal();
                    }
                    const float NudgeStep = FMath::Clamp(SelfAgentRadius * 0.65f, 45.f, 110.f);
                    FVector NudgeCand(Loc.X + NudgeDir.X * NudgeStep, Loc.Y + NudgeDir.Y * NudgeStep, Loc.Z);
                    if (PathSys && PathSys->IsGridBuilt() && PathSys->IsTraversable(NudgeCand, NavDom))
                    {
                        SetActorLocation(NudgeCand);
                    }
                    RequestPathTo(Goal, bLastAvoidThreat);
                }
            }
            else if (StuckEscalation == 2 && NoProgressTimer >= 4.0f)
            {
                // Escalation 3: Snap goal to nearest island-safe traversable point and replan cleanly
                if (PathSys && PathSys->IsGridBuilt())
                {
                    const FVector SnappedGoal = PathSys->ClampToNearestTraversableForStart(GetActorLocation(), Goal, NavDom, SelfAgentRadius);
                    if (bHasMove && !AttackTarget.IsValid() && !bForceFireGround && !bForceFireEntity)
                    {
                        MoveTarget.X = SnappedGoal.X;
                        MoveTarget.Y = SnappedGoal.Y;
                    }
                    RequestPathTo(SnappedGoal, bLastAvoidThreat);
                }
                else
                {
                    RequestPathTo(Goal, bLastAvoidThreat);
                }
                BestGoalDist = TNumericLimits<float>::Max();
                NoProgressTimer = 0.f;
                StuckEscalation = 0;
            }
        }
        StuckCheckPos = Loc;
        StuckAccum = NoProgressTimer;
    }
    else
    {
        ResetPathProgressTracking();
    }
}

bool AWW3Entity::IsDroneCarrierUnit() const
{
    if (IsBuilding()) return false;
    const FString KL = Def.Key.ToString().ToLower();
    return Def.bDroneCarrier || KL == TEXT("dcarrier") || KL == TEXT("drone_carrier");
}

bool AWW3Entity::IsSubmarineUnit() const
{
    if (Def.Category != EWW3Category::Naval) return false;
    const FString KL = Def.Key.ToString().ToLower();
    return Def.bSubmarine || KL == TEXT("sub") || Def.Cls == TEXT("sub");
}

bool AWW3Entity::IsStandoffFragileUnit() const
{
    if (IsBuilding()) return false;
    const FString KL = Def.Key.ToString().ToLower();
    const FString CL = Def.Cls.ToString().ToLower();
    return KL == TEXT("sniper") || KL == TEXT("snipe") || CL == TEXT("snipe")
        || KL == TEXT("at") || KL == TEXT("atk") || CL == TEXT("at")
        || KL == TEXT("arty") || CL == TEXT("arty")
        || KL == TEXT("mlrs") || CL == TEXT("mlrs")
        || IsDroneCarrierUnit();
}

float AWW3Entity::ScoreTargetPriority(const AWW3Entity* Candidate, float DistUU, bool bIsBuilding, EWW3Category CandCat) const
{
    float Score = DistUU + (bIsBuilding ? 750.f : 0.f);
    if (!Candidate) return Score;

    const FString SelfKeyL = Def.Key.ToString().ToLower();
    const FString SelfClsL = Def.Cls.ToString().ToLower();
    const FString SelfWepL = Def.Weapon.Type.ToString().ToLower();
    const FString CandKeyL = Candidate->Def.Key.ToString().ToLower();
    const FString CandClsL = Candidate->Def.Cls.ToString().ToLower();

    // Weapon-vs-Armor effectiveness bonus via canonical WW3CombatRules + GameMode matrix
    const uint8 WepCls = MapWeaponToMassClass(Def.Weapon.Type);
    const uint8 ArmCls = ResolveCombatRulesArmorClass(Candidate);
    const float RulesMult = WW3CombatRules::GetWeaponVsArmorMultiplier(WepCls, ArmCls);
    const FName ArmorName = (CandCat == EWW3Category::Aircraft) ? FName(TEXT("air")) : (bIsBuilding ? FName(TEXT("bld")) : Candidate->Def.Armor);
    const float GMMult = GM ? GM->DamageMultiplier(Def.Weapon.Type, ArmorName) : 1.0f;
    const float EffMult = FMath::Max(RulesMult, GMMult);
    Score -= FMath::Clamp((EffMult - 1.0f) * 900.f, -900.f, 1200.f);

    // Finish-off wounded target bonus
    if (Candidate->GetHealthRatio() < 0.35f)
    {
        Score -= 450.f;
    }

    // Anti-flanker urgency: prioritize whoever is currently shooting us!
    if (Candidate->GetAttackTarget() == this || LastAttackerEntity.Get() == Candidate)
    {
        Score -= 600.f;
    }

    // Role-specific tactical priority weights
    const bool bIsATUnit = (SelfClsL == TEXT("at") || SelfKeyL == TEXT("at") || SelfKeyL == TEXT("atk") || SelfWepL == TEXT("at"));
    const bool bIsTankUnit = (SelfClsL == TEXT("tank") || SelfKeyL == TEXT("tank") || SelfKeyL == TEXT("mbt") || SelfKeyL == TEXT("super_tank") || SelfKeyL == TEXT("overlord"));
    const bool bIsSniperUnit = (SelfClsL == TEXT("snipe") || SelfKeyL == TEXT("sniper") || SelfKeyL == TEXT("snipe") || SelfWepL == TEXT("snipe"));
    const bool bIsAAUnit = (Def.bAirOnly || SelfClsL == TEXT("aa") || SelfClsL == TEXT("sam") || SelfKeyL == TEXT("sam")) && !bIsATUnit;

    const bool bCandIsArmor = (!bIsBuilding && CandCat == EWW3Category::Vehicle
        && (Candidate->Def.Armor == TEXT("heavy") || CandClsL == TEXT("tank") || CandClsL == TEXT("ifv") || CandKeyL == TEXT("tank") || CandKeyL == TEXT("super_tank") || CandKeyL == TEXT("overlord")));
    const bool bCandIsAT = (CandClsL == TEXT("at") || CandKeyL == TEXT("at") || CandKeyL == TEXT("atk"));

    if (bIsATUnit && bCandIsArmor)
    {
        Score -= 1400.f;
    }
    if (bIsTankUnit && (bCandIsArmor || bCandIsAT))
    {
        Score -= 1200.f;
    }
    if (bIsSniperUnit)
    {
        if (CandCat == EWW3Category::Infantry)
        {
            Score -= 1200.f;
        }
        else if (bCandIsArmor)
        {
            Score += 2500.f;
        }
    }
    if (bIsAAUnit && CandCat == EWW3Category::Aircraft)
    {
        Score -= 1600.f;
    }

    return Score;
}

void AWW3Entity::TickSupportAurasAndSpecialRoles(float Dt)
{
    if (!GM || !IsAlive() || bInGarrison || bDead) return;
    UWorld* W = GetWorld();
    if (!W) return;
    const float NowSec = W->GetTimeSeconds();
    const FString KeyL = Def.Key.ToString().ToLower();
    const FString ClsL = Def.Cls.ToString().ToLower();
    const FVector MyLoc = GetActorLocation();

    // 1. Decoys (dtank/dsam/darty): periodically fire harmless blank muzzle flashes at visible enemies to bait fire!
    if (KeyL == TEXT("dtank") || KeyL == TEXT("dsam") || KeyL == TEXT("darty"))
    {
        DecoyFireTimer -= Dt;
        if (DecoyFireTimer <= 0.f)
        {
            DecoyFireTimer = FMath::FRandRange(2.5f, 4.5f);
            TArray<AWW3Entity*> Nearby;
            GM->QueryEntitiesInRadius(MyLoc, 2400.f, Nearby);
            for (AWW3Entity* E : Nearby)
            {
                if (IsValid(E) && E->IsAlive() && GM->AreEnemies(Team, E->Team) && !E->IsCloaked())
                {
                    const FVector Dir = (E->GetActorLocation() - MyLoc).GetSafeNormal2D();
                    const FVector FakeMuzzle = MyLoc + Dir * (VisualRadius * 0.85f) + FVector(0.f, 0.f, VisualHeight * 0.65f);
                    GM->SpawnMuzzleBlast(FakeMuzzle, Dir, 115.f, true);
                    if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        Aud->PlayWeaponShot(KeyL == TEXT("dtank") ? EWW3WeaponAudioClass::TankCannon : EWW3WeaponAudioClass::Artillery_Launch, FakeMuzzle, this, 0.90f);
                    }
                    break;
                }
            }
        }
        return;
    }

    // 2. Minelayer (minel) drops sea mines behind it while moving over water
    if (KeyL == TEXT("minel") && Def.Category == EWW3Category::Naval)
    {
        MineDropTimer -= Dt;
        if (MineDropTimer <= 0.f && bIsCurrentlyMoving)
        {
            MineDropTimer = 6.5f;
            if (GActiveSeaMines.Num() >= 48) GActiveSeaMines.RemoveAt(0);
            const FVector DropPos = MyLoc - GetActorForwardVector().GetSafeNormal2D() * (VisualRadius + 80.f);
            GActiveSeaMines.Add({ Team, FVector(DropPos.X, DropPos.Y, -65.f), 240.f, NowSec });
            if (FApp::CanEverRender() && GM->ActiveFXCount < 48)
            {
                GM->SpawnImpactFX(FVector(DropPos.X, DropPos.Y, -58.f), 85.f, FLinearColor(0.85f, 0.25f, 0.16f, 0.9f), 1.4f);
            }
        }
    }

    // 3. Throttled passive aura ticks (every 0.5s — ultra lightweight!)
    SupportAuraTimer -= Dt;
    if (SupportAuraTimer > 0.f) return;
    const float AuraDt = 0.5f;
    SupportAuraTimer = AuraDt;

    // 3a. Sea-mine detonation check for moving enemy naval vessels & minesweeper clearing (`sweep`)
    if (GActiveSeaMines.Num() > 0 && Def.Category == EWW3Category::Naval)
    {
        for (int32 mi = GActiveSeaMines.Num() - 1; mi >= 0; --mi)
        {
            FWW3SeaMineRecord& Mine = GActiveSeaMines[mi];
            if (NowSec < Mine.PlacedTime || (NowSec - Mine.PlacedTime) > 180.f)
            {
                GActiveSeaMines.RemoveAtSwap(mi);
                continue;
            }
            if (GM->AreEnemies(Team, Mine.Team))
            {
                const float D2 = static_cast<float>(FVector::DistSquared2D(MyLoc, Mine.Pos));
                if (KeyL == TEXT("sweep") && D2 <= FMath::Square(900.f))
                {
                    GM->SpawnImpactFX(FVector(Mine.Pos.X, Mine.Pos.Y, -55.f), 130.f, FLinearColor(0.65f, 0.92f, 1.0f, 0.9f), 0.7f);
                    GM->PushFloatingCombatText(TEXT("MINE CLEARED"), Mine.Pos + FVector(0.f, 0.f, 95.f), FLinearColor(0.42f, 0.92f, 1.0f, 1.f), 1.4f);
                    GActiveSeaMines.RemoveAtSwap(mi);
                }
                else if (D2 <= FMath::Square(Mine.RadiusUU + VisualRadius * 0.45f))
                {
                    GM->SpawnImpactFX(Mine.Pos + FVector(0.f, 0.f, 20.f), 260.f, FLinearColor(1.0f, 0.55f, 0.16f, 1.f), 1.1f);
                    ApplyHit(180.f, nullptr, TEXT("boom"), FVector::UpVector);
                    GActiveSeaMines.RemoveAtSwap(mi);
                }
            }
        }
    }

    // 3b. Sonar reveal aura (2600 UU) for sub, ship, carrier, boat, heli
    if (KeyL == TEXT("sub") || KeyL == TEXT("ship") || KeyL == TEXT("carrier") || KeyL == TEXT("boat") || ClsL == TEXT("sub") || ClsL == TEXT("ship") || IsHeliAircraft())
    {
        SonarPulseTimer -= AuraDt;
        if (SonarPulseTimer <= 0.f)
        {
            SonarPulseTimer = 0.6f;
            TArray<AWW3Entity*> SonarHits;
            GM->QueryEntitiesInRadius(MyLoc, 2600.f, SonarHits);
            for (AWW3Entity* E : SonarHits)
            {
                if (IsValid(E) && E->IsAlive() && GM->AreEnemies(Team, E->Team) && (E->Def.bStealth || E->IsSubmarineUnit()))
                {
                    E->RevealStealth(1.8f);
                }
            }
        }
    }

    // 3c. Medic passive healing aura (+14 HP/s within 850 UU) & auto-follow wounded friendly infantry when idle
    if (KeyL == TEXT("medic") || ClsL == TEXT("medic"))
    {
        TArray<AWW3Entity*> Allies;
        GM->QueryEntitiesInRadius(MyLoc, 850.f, Allies);
        AWW3Entity* NearestWounded = nullptr;
        float BestD2 = TNumericLimits<float>::Max();
        for (AWW3Entity* E : Allies)
        {
            if (!IsValid(E) || E == this || !E->IsAlive() || E->Team != Team || E->Def.Category != EWW3Category::Infantry) continue;
            if (E->Health < E->MaxHealth - 0.5f)
            {
                E->Health = FMath::Min(E->MaxHealth, E->Health + 14.f * AuraDt);
                const float D2 = static_cast<float>(FVector::DistSquared2D(MyLoc, E->GetActorLocation()));
                if (D2 < BestD2) { BestD2 = D2; NearestWounded = E; }
                if (FApp::CanEverRender() && GM->ActiveFXCount < 40 && FMath::FRand() < 0.25f)
                {
                    GM->SpawnImpactFX(E->GetActorLocation() + FVector(0.f, 0.f, 95.f), 58.f, FLinearColor(0.22f, 0.96f, 0.42f, 0.9f), 0.35f);
                }
            }
        }
        if (NearestWounded && !bHasMove && !bExplicitAttackOrder && BestD2 > FMath::Square(260.f))
        {
            MoveTarget = NearestWounded->GetActorLocation();
            bHasMove = true;
            bAttackMove = false;
            RequestPathTo(MoveTarget, false);
        }
    }

    // 3d. EW jamming aura (2600 UU): -25% enemy accuracy/ROF, 35% suicide drone scramble, periodic auto-EMP pulse!
    if (KeyL == TEXT("ew") || ClsL == TEXT("ew") || Def.bEWJammer || bIsEWVehicleUnit)
    {
        TArray<AWW3Entity*> NearUnits;
        GM->QueryEntitiesInRadius(MyLoc, 2600.f, NearUnits);
        int32 CloseHostiles = 0;
        for (AWW3Entity* E : NearUnits)
        {
            if (!IsValid(E) || !E->IsAlive() || !GM->AreEnemies(Team, E->Team)) continue;
            E->EWJammedTimer = FMath::Max(E->EWJammedTimer, 1.2f);
            if (FVector::DistSquared2D(MyLoc, E->GetActorLocation()) <= FMath::Square(1800.f))
            {
                ++CloseHostiles;
            }
            if (E->IsSuicideDrone() && FMath::FRand() < 0.08f) // ~35% chance over 2.2s exposure to scramble early!
            {
                GM->PushFloatingCombatText(TEXT("DRONE JAMMED!"), E->GetActorLocation() + FVector(0.f, 0.f, 80.f), FLinearColor(0.18f, 0.90f, 1.0f, 1.f), 1.4f);
                E->DetonateKamikaze(E->GetActorLocation(), nullptr);
            }
        }
        if (CloseHostiles >= 3 && EWEmpAutoCooldown <= 0.f)
        {
            EWEmpAutoCooldown = 14.f;
            GM->PushFloatingCombatText(TEXT("AUTO EMP PULSE!"), MyLoc + FVector(0.f, 0.f, VisualHeight + 90.f), FLinearColor(0.16f, 0.88f, 1.0f, 1.f), 1.6f);
            for (AWW3Entity* E : NearUnits)
            {
                if (IsValid(E) && E->IsAlive() && GM->AreEnemies(Team, E->Team) && !E->IsBuilding()
                    && FVector::DistSquared2D(MyLoc, E->GetActorLocation()) <= FMath::Square(1800.f))
                {
                    E->EWDisabledTimer = FMath::Max(E->EWDisabledTimer, 1.8f);
                }
            }
        }
    }

    // 3e. Counter-Battery Radar (cbr): reveal any enemy arty/MLRS that fires within 14000 UU!
    if (KeyL == TEXT("cbr") || KeyL == TEXT("radar"))
    {
        for (const FWW3ArtilleryShotRecord& Shot : GRecentArtilleryShots)
        {
            if (NowSec < Shot.WorldTime || (NowSec - Shot.WorldTime) > 5.0f) continue;
            if (!GM->AreEnemies(Team, Shot.Team)) continue;
            if (FVector::DistSquared2D(MyLoc, Shot.Pos) <= FMath::Square(14000.f))
            {
                TArray<AWW3Entity*> Spies;
                GM->QueryEntitiesInRadius(Shot.Pos, 450.f, Spies);
                for (AWW3Entity* S : Spies)
                {
                    if (IsValid(S) && S->IsAlive() && S->Team == Shot.Team)
                    {
                        S->RevealStealth(6.0f);
                    }
                }
            }
        }
    }

    // 3f. Recon / UAV / Jeep passive stealth-reveal & +15% accuracy spotting aura (2800 UU)
    if (KeyL == TEXT("recon") || KeyL == TEXT("uav") || KeyL == TEXT("jeep") || ClsL == TEXT("recon"))
    {
        TArray<AWW3Entity*> InSight;
        GM->QueryEntitiesInRadius(MyLoc, 2800.f, InSight);
        for (AWW3Entity* E : InSight)
        {
            if (!IsValid(E) || !E->IsAlive()) continue;
            if (GM->AreEnemies(Team, E->Team) && E->Def.bStealth)
            {
                E->RevealStealth(1.8f);
            }
            else if (E->Team == Team && !E->IsBuilding())
            {
                E->SpottedAccuracyBuffTimer = FMath::Max(E->SpottedAccuracyBuffTimer, 1.2f);
            }
        }
    }

    // 3g. Commissar (+20% ROF), Officer (+morale/suppression recovery), RaidLead (+15% speed & ROF) within 1100 UU
    if (KeyL == TEXT("commissar") || KeyL == TEXT("officer") || KeyL == TEXT("raidlead"))
    {
        TArray<AWW3Entity*> BuffTargets;
        GM->QueryEntitiesInRadius(MyLoc, 1100.f, BuffTargets);
        for (AWW3Entity* E : BuffTargets)
        {
            if (!IsValid(E) || !E->IsAlive() || E->Team != Team || E->IsBuilding()) continue;
            if (KeyL == TEXT("commissar")) E->CommissarAuraTimer = FMath::Max(E->CommissarAuraTimer, 1.2f);
            if (KeyL == TEXT("officer"))   E->OfficerAuraTimer   = FMath::Max(E->OfficerAuraTimer, 1.2f);
            if (KeyL == TEXT("raidlead"))  E->RaidLeadAuraTimer  = FMath::Max(E->RaidLeadAuraTimer, 1.2f);
        }
    }

    // 3h. Hacker: passively siphon +$18/s within 3200 UU of enemy buildings & stun nearest enemy radar/vehicle for 4s!
    if (KeyL == TEXT("hacker"))
    {
        TArray<AWW3Entity*> NearEnemies;
        GM->QueryEntitiesInRadius(MyLoc, 3200.f, NearEnemies);
        bool bSiphoned = false;
        AWW3Entity* StunCandidate = nullptr;
        float BestStunD2 = TNumericLimits<float>::Max();
        for (AWW3Entity* E : NearEnemies)
        {
            if (!IsValid(E) || !E->IsAlive() || !GM->AreEnemies(Team, E->Team)) continue;
            if (E->IsBuilding() && !bSiphoned)
            {
                bSiphoned = true;
                if (FWW3TeamState* MyT = GM->GetTeam(Team)) MyT->Funds += 18.f * AuraDt;
                if (FWW3TeamState* EnT = GM->GetTeam(E->Team)) EnT->Funds = FMath::Max(0.f, EnT->Funds - 18.f * AuraDt);
            }
            if ((E->Def.Category == EWW3Category::Vehicle || E->Def.Key == TEXT("radar") || E->Def.Key == TEXT("cbr")) && E->EWDisabledTimer <= 0.f)
            {
                const float D2 = static_cast<float>(FVector::DistSquared2D(MyLoc, E->GetActorLocation()));
                if (D2 < BestStunD2) { BestStunD2 = D2; StunCandidate = E; }
            }
        }
        if (StunCandidate && HackerStunCooldown <= 0.f)
        {
            HackerStunCooldown = 16.f;
            StunCandidate->EWDisabledTimer = FMath::Max(StunCandidate->EWDisabledTimer, 4.0f);
            GM->PushFloatingCombatText(TEXT("HACKED 4s!"), StunCandidate->GetActorLocation() + FVector(0.f, 0.f, StunCandidate->VisualHeight + 70.f), FLinearColor(0.28f, 0.96f, 0.72f, 1.f), 1.6f);
        }
    }
}

AWW3Entity* AWW3Entity::FindTarget() const
{
    if (!GM || EWDisabledTimer > 0.f || bPoweredOffline) return nullptr;
    const float Range = RangeUU() * FMath::Max(0.5f, GM->CurrentWeather.Vis);
    const bool bAntiDroneKit = (Def.Category == EWW3Category::Infantry && InfantryKit == EWW3InfantryKit::AntiDrone);
    const bool bAirOnlyUnit = Def.bAirOnly || ((Def.Cls == TEXT("aa") || Def.Cls == TEXT("sam") || Def.Key == TEXT("sam")) && Def.Cls != TEXT("at") && Def.Key != TEXT("at") && Def.Key != TEXT("atk"));
    const bool bAirGuardCapable = (Def.Weapon.AntiAir > 0 || IsJetAircraft());
    float ScanR = FMath::Max(Range, IsSuicideDrone() ? 3200.f : 1950.f);
    if (bGuardOrder)
    {
        const float GuardScanFloor = bAirGuardCapable ? 3600.f : 2400.f;
        ScanR = FMath::Max(ScanR, FMath::Max(Range * 1.65f, GuardScanFloor));
    }
    const float GuardLeashMaxDist = bGuardOrder
        ? (FMath::Max(RangeUU() * 2.0f, bAirGuardCapable ? 4800.f : 2800.f) + RangeUU())
        : 0.f;
    const float GuardLeashMaxDistSq = GuardLeashMaxDist * GuardLeashMaxDist;
    const float MinRngUU = (Def.MinRange > 0.f) ? (Def.MinRange * GM->UUPerSimPx) : 0.f;
    AWW3Entity* Best = nullptr;
    float BestScore = TNumericLimits<float>::Max();
    const FVector Me = GetActorLocation();

    if (UWorld* W = GetWorld())
    {
        const FWW3SpatialHashGrid& Grid = GM->GetEntitySpatialGrid();
        const TArray<FWW3EntitySpatialEntry>& Entries = GM->GetEntitySpatialEntries();
        // Query slightly beyond ScanR to account for large enemy building radii
        Grid.QueryRadius(static_cast<float>(Me.X), static_cast<float>(Me.Y), ScanR + 900.f, [&](int32 EntryIdx) -> bool
        {
            const FWW3EntitySpatialEntry& Entry = Entries[EntryIdx];
            if (!GM->AreEnemies(Team, Entry.Team)) return true;
            if (Entry.Category == EWW3Category::Aircraft && Def.Weapon.AntiAir <= 0 && !bAntiDroneKit) return true;
            // Fixed AT lockout bug: units with AntiAir >= 2 STILL target ground units unless explicitly air-only (aa/sam/bAirOnly)!
            if (Entry.Category != EWW3Category::Aircraft && bAirOnlyUnit) return true;
            if (bGuardOrder)
            {
                const float GDX = Entry.Pos.X - static_cast<float>(GuardAnchor.X);
                const float GDY = Entry.Pos.Y - static_cast<float>(GuardAnchor.Y);
                if (GDX * GDX + GDY * GDY > GuardLeashMaxDistSq) return true;
            }
            const float DX = Entry.Pos.X - static_cast<float>(Me.X);
            const float DY = Entry.Pos.Y - static_cast<float>(Me.Y);
            const float D2 = DX * DX + DY * DY;
            if (Entry.bIsCloaked && D2 > FMath::Square(850.f)) return true;
            const float D = FMath::Sqrt(D2) - Entry.SelectRadiusUU;
            if (D > ScanR || (MinRngUU > 0.f && D < MinRngUU)) return true;
            AWW3Entity* E = Entry.Entity.Get();
            if (!E || !E->IsAlive()) return true;
            if (Entry.Category == EWW3Category::Aircraft && Def.Weapon.AntiAir <= 0)
            {
                if (!E->IsDroneAircraft() || D > 1800.f) return true;
            }
            if (GM->DoesSmokeBlockLineOfFire(Me, E->GetActorLocation(), Def.Weapon.Type)) return true;
            float Score = ScoreTargetPriority(E, D, Entry.bIsBuilding, Entry.Category);
            if (bGuardOrder && bAirGuardCapable && Entry.Category == EWW3Category::Aircraft)
            {
                Score -= 800.f;
            }
            if (Score < BestScore)
            {
                BestScore = Score;
                Best = E;
            }
            return true;
        });
        return Best;
    }

    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive() || !GM->AreEnemies(Team, E->Team)) continue;
        if (bGuardOrder && FVector::DistSquared2D(GuardAnchor, E->GetActorLocation()) > GuardLeashMaxDistSq) continue;
        if (E->IsCloaked() && FVector::DistSquared2D(Me, E->GetActorLocation()) > FMath::Square(850.f)) continue;
        if (E->Def.Category == EWW3Category::Aircraft && Def.Weapon.AntiAir <= 0)
        {
            if (!bAntiDroneKit || !E->IsDroneAircraft()) continue;
        }
        if (E->Def.Category != EWW3Category::Aircraft && bAirOnlyUnit) continue;
        const float D = static_cast<float>(FVector::Dist2D(Me, E->GetActorLocation())) - E->GetSelectRadius();
        if (D > ScanR || (MinRngUU > 0.f && D < MinRngUU)) continue;
        if (E->Def.Category == EWW3Category::Aircraft && Def.Weapon.AntiAir <= 0 && D > 1800.f) continue;
        if (GM->DoesSmokeBlockLineOfFire(Me, E->GetActorLocation(), Def.Weapon.Type)) continue;
        float Score = ScoreTargetPriority(E, D, E->IsBuilding(), E->Def.Category);
        if (bGuardOrder && bAirGuardCapable && E->Def.Category == EWW3Category::Aircraft)
        {
            Score -= 800.f;
        }
        if (Score < BestScore) { BestScore = Score; Best = E; }
    }
    return Best;
}

uint8 AWW3Entity::MapWeaponToMassClass(FName WepType)
{
    if (WepType == TEXT("arty") || WepType == TEXT("rocket") || WepType == TEXT("missile")
        || WepType == TEXT("mortar") || WepType == TEXT("bomb") || WepType == TEXT("boom") || WepType == TEXT("bb"))
    {
        return 3;
    }
    if (WepType == TEXT("tank") || WepType == TEXT("cannon") || WepType == TEXT("ap")
        || WepType == TEXT("at") || WepType == TEXT("shell"))
    {
        return 2;
    }
    if (WepType == TEXT("auto") || WepType == TEXT("aa") || WepType == TEXT("hmg"))
    {
        return 1;
    }
    return 0;
}

void AWW3Entity::UpdateCohVehicleScorch(float ScorchAlpha)
{
    const float Clamped = FMath::Clamp(ScorchAlpha, 0.f, 1.f);
    CohLastDamageScorch = Clamped;
    for (UMaterialInstanceDynamic* MID : CohDamageMIDs)
    {
        if (MID) MID->SetScalarParameterValue(TEXT("DamageScorch"), Clamped);
    }
}

void AWW3Entity::UpdateCohGunElevation(float Dt, const FVector& AimWorldPos, bool bHasTarget)
{
    if (!bResolvedCohVehicle || !GunPivot) return;
    float DesiredPitch = bCohIsAntiAir ? 16.f : 0.f;
    if (bHasTarget)
    {
        const FVector GunLoc = GunPivot->GetComponentLocation();
        const float Dist2D = FMath::Max(100.f, static_cast<float>(FVector::Dist2D(GunLoc, AimWorldPos)));
        const float DeltaZ = static_cast<float>(AimWorldPos.Z - GunLoc.Z);
        const float MinP = bCohIsAntiAir ? -10.f : -8.f;
        const float MaxP = bCohIsAntiAir ? 55.f : 20.f;
        DesiredPitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(DeltaZ, Dist2D)), MinP, MaxP);
    }
    CohGunPitchDeg = FMath::FInterpTo(CohGunPitchDeg, DesiredPitch, FMath::Clamp(Dt, 0.001f, 0.05f), 6.5f);
    GunPivot->SetRelativeRotation(FRotator(CohGunPitchDeg, 0.f, 0.f));
}

void AWW3Entity::UpdateTurretAim(float Dt, const FVector& AimWorldPos, bool bHasTarget)
{
    if (!bHasIndependentTurret || !TurretPivot || bSpinningRadarTurret) return;
    const float ClampedDt = FMath::Clamp(Dt, 0.001f, 0.05f);

    // True gyro-stabilization: counter-rotate TurretYawDeg by DeltaHullYaw so main gun stays dead-locked on target as the hull weaves over dunes!
    const float CurHullYaw = static_cast<float>(GetActorRotation().Yaw);
    if (bHasLastTurretHullYaw)
    {
        const float DeltaHullYaw = FRotator::NormalizeAxis(CurHullYaw - LastTurretHullYawDeg);
        if (bHasTarget || TransientTurretHoldTimer > 0.f)
        {
            TurretYawDeg = FRotator::NormalizeAxis(TurretYawDeg - DeltaHullYaw);
        }
    }
    LastTurretHullYawDeg = CurHullYaw;
    bHasLastTurretHullYaw = true;

    float DesiredRelYaw = 0.f;
    if (bHasTarget)
    {
        const FVector Dir = (AimWorldPos - GetActorLocation()).GetSafeNormal2D();
        if (!Dir.IsNearlyZero())
        {
            DesiredRelYaw = FRotator::NormalizeAxis(static_cast<float>(Dir.Rotation().Yaw) - CurHullYaw);
        }
    }

    // Smooth accel/decel damped turret traverse with per-class traverse speed (52 SPG / 85 MBT / 145 IFV-AA)
    const float Delta = FRotator::NormalizeAxis(DesiredRelYaw - TurretYawDeg);
    const float MaxRate = FMath::Max(10.f, TurretTurnRateDegSec);
    const float BrakeFrac = FMath::Clamp(FMath::Abs(Delta) / 14.f, 0.f, 1.f);
    const float DesiredVel = FMath::Sign(Delta) * MaxRate * FMath::Sqrt(BrakeFrac);
    CurrentTurretVelDegSec = FMath::FInterpConstantTo(CurrentTurretVelDegSec, DesiredVel, ClampedDt, MaxRate * 5.5f);
    float Step = CurrentTurretVelDegSec * ClampedDt;
    if (Step * Delta > 0.f && FMath::Abs(Step) > FMath::Abs(Delta))
    {
        Step = Delta;
        CurrentTurretVelDegSec = Delta / ClampedDt;
    }
    TurretYawDeg = FRotator::NormalizeAxis(TurretYawDeg + Step);
    TurretPivot->SetRelativeRotation(FRotator(0.f, TurretYawDeg, 0.f));
    UpdateCohGunElevation(ClampedDt, AimWorldPos, bHasTarget);

    // Hydraulic turret traverse audio modulation (0.001f idle -> 0.55f slewing when |DeltaTurretYaw / Dt| > 6 deg/s)
    if (!IsBuilding() && Def.Category == EWW3Category::Vehicle && FApp::CanEverRender())
    {
        if (!TurretTraverseAudioComp)
        {
            if (UWorld* W = GetWorld())
            {
                if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                {
                    TurretTraverseAudioComp = Aud->SpawnTurretTraverseLoop(RootComponent);
                }
            }
        }
        if (TurretTraverseAudioComp && IsValid(TurretTraverseAudioComp))
        {
            const float SlewRate = FMath::Abs(Step) / ClampedDt;
            const float TargetAudioVol = (SlewRate > 6.f && !IsHidden() && IsAlive())
                ? FMath::Lerp(0.18f, 0.55f, FMath::Clamp((SlewRate - 6.f) / FMath::Max(20.f, MaxRate), 0.f, 1.f))
                : 0.001f;
            TurretAudioVol = FMath::FInterpTo(TurretAudioVol, TargetAudioVol, ClampedDt, 8.f);
            TurretTraverseAudioComp->SetVolumeMultiplier(TurretAudioVol);
            TurretTraverseAudioComp->SetPitchMultiplier(FMath::Lerp(0.92f, 1.12f, FMath::Clamp(SlewRate / FMath::Max(30.f, MaxRate), 0.f, 1.f)));
        }
    }
}

void AWW3Entity::TickCombat(float Dt)
{
    bEngagingMassTarget = false;
    if (Def.Weapon.Damage <= 0.f || Def.bNoAttack)
    {
        UpdateTurretAim(Dt, FVector::ZeroVector, false);
        return;
    }
    if (EWDisabledTimer > 0.f || bPoweredOffline)
    {
        AttackTarget = nullptr;
        UpdateTurretAim(Dt, FVector::ZeroVector, false);
        return;
    }
    // P4 Parity: TurretJammed (MainGunDestroyed) slows fire cooldown by 1.60x rather than locking out firing!
    // ww3rts.pages.dev Test Range Passive rule: enemy targets stand still and do NOT fire back!
    if (GM && GM->MatchMode == EWW3MatchMode::TestRange && Team != 0 && GM->TestRangeAIMode == EWW3TestRangeAI::Passive)
    {
        AttackTarget = nullptr;
        UpdateTurretAim(Dt, FVector::ZeroVector, false);
        return;
    }
    Cooldown -= Dt;
    // Empty-ammo Infantry continue firing with degraded fallback damage/cooldown; vehicles/aircraft must resupply.
    if (IsRouting() || (IsOutOfAmmo() && Def.Category != EWW3Category::Infantry))
    {
        UpdateTurretAim(Dt, FVector::ZeroVector, false);
        return;
    }

    // Helper: face target hull cleanly for units without independent turret
    auto FaceTargetHullIfStationary = [&](const FVector& AimWorldPos)
    {
        if (IsBuilding()) return;
        const FVector Dir = (AimWorldPos - GetActorLocation()).GetSafeNormal2D();
        if (Dir.IsNearlyZero()) return;
        const bool bMovingNow = bHasMove || (CurrentVel2D.SizeSquared() > 400.f);
        if (Def.Category == EWW3Category::Infantry)
        {
            if (!bMovingNow)
            {
                SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, Dir.Rotation().Yaw, 0.f), Dt, 360.f));
            }
        }
        else if (Def.Category == EWW3Category::Vehicle)
        {
            // Smart Armor Facing: turreted tracked tanks ALSO neutral-steer thick front armor hull toward AttackTarget or flanker (beyond ±25 deg)!
            if (!bMovingNow && VehiclePhys.bTrackedNeutralTurn)
            {
                FVector FaceDir = Dir;
                if (LastDamageSourceTimer > 0.f && !LastDamageSourceDir.IsNearlyZero())
                {
                    FaceDir = (-LastDamageSourceDir).GetSafeNormal2D();
                }
                if (!FaceDir.IsNearlyZero())
                {
                    const FRotator CurR = GetActorRotation();
                    const float WantYaw = static_cast<float>(FaceDir.Rotation().Yaw);
                    const float AbsDiff = FMath::Abs(FRotator::NormalizeAxis(WantYaw - static_cast<float>(CurR.Yaw)));
                    if (!bHasIndependentTurret || AbsDiff > 25.f)
                    {
                        const FRotator NextR = FMath::RInterpConstantTo(CurR, FRotator(0.f, WantYaw, 0.f), Dt, VehiclePhys.TurnRateDegSec);
                        SetActorRotation(NextR);
                        const float PivotRate = FMath::Abs(FRotator::NormalizeAxis(static_cast<float>(NextR.Yaw - CurR.Yaw))) / FMath::Clamp(Dt, 0.001f, 0.05f);
                        LastNeutralTurnNorm = FMath::Max(LastNeutralTurnNorm, FMath::Clamp(PivotRate / FMath::Max(25.f, VehiclePhys.TurnRateDegSec), 0.f, 1.f));
                    }
                }
            }
        }
        else if (Def.Category == EWW3Category::Aircraft)
        {
            if (IsHeliAircraft() && !bMovingNow)
            {
                SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, Dir.Rotation().Yaw, 0.f), Dt, 95.f));
            }
        }
        else if (Def.Category == EWW3Category::Naval)
        {
            if (!bMovingNow)
            {
                const float NavalTurnRate = Def.bAircraftCarrier ? 24.f : 32.f;
                SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, Dir.Rotation().Yaw, 0.f), Dt, NavalTurnRate));
            }
        }
    };

    // Wave 3 Force-Fire Ground (Ctrl+Click): aim turret & bombard exact ground point (damages Entities, Mass & CoverProps!)
    if (bForceFireGround)
    {
        UpdateTurretAim(Dt, ForceFireLocation, true);
        const float DistToGround = static_cast<float>(FVector::Dist2D(ForceFireLocation, GetActorLocation()));
        if (DistToGround <= RangeUU())
        {
            FaceTargetHullIfStationary(ForceFireLocation);
            if (IsJetAircraft())
            {
                const FVector ToGround2D = (ForceFireLocation - GetActorLocation()).GetSafeNormal2D();
                const bool bJetAligned = !ToGround2D.IsNearlyZero() && FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToGround2D) > 0.35f;
                if (JetBreakawayTimer > 0.f || !bJetAligned)
                {
                    return;
                }
            }
            if (Cooldown <= 0.f)
            {
                FireAtPoint(ForceFireLocation, true);
            }
        }
        return;
    }

    // C&C Generals Force-Fire Entity (Ctrl+Right-Click on any entity, including friendly/neutral)
    if (bForceFireEntity)
    {
        AWW3Entity* FFT = ForceFireTarget.Get();
        if (!FFT || !FFT->IsAlive())
        {
            bForceFireEntity = false;
            ForceFireTarget.Reset();
            UpdateTurretAim(Dt, FVector::ZeroVector, false);
            return;
        }
        UpdateTurretAim(Dt, FFT->GetActorLocation(), true);
        const float DistToFF = static_cast<float>(FVector::Dist2D(FFT->GetActorLocation(), GetActorLocation())) - FFT->GetSelectRadius();
        if (DistToFF <= RangeUU())
        {
            FaceTargetHullIfStationary(FFT->GetActorLocation());
            if (IsJetAircraft())
            {
                const FVector ToTarget2D = (FFT->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
                const bool bJetAligned = !ToTarget2D.IsNearlyZero() && FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToTarget2D) > 0.35f;
                if (JetBreakawayTimer > 0.f || !bJetAligned)
                {
                    return;
                }
            }
            if (Cooldown <= 0.f)
            {
                FireAt(FFT);
            }
        }
        return;
    }

    ScanTimer -= Dt;
    if (TransientTurretHoldTimer > 0.f)
    {
        TransientTurretHoldTimer = FMath::Max(0.f, TransientTurretHoldTimer - Dt);
    }
    AWW3Entity* T = AttackTarget.Get();
    if (T && !T->IsAlive()) { AttackTarget = nullptr; T = nullptr; }

    if (!T && ScanTimer <= 0.f)
    {
        ScanTimer = (bAttackMove || bGuardOrder) ? 0.20f : 0.30f;
        AWW3Entity* Found = FindTarget();
        const bool bTestRangeIdleHold = (GM && GM->MatchMode == EWW3MatchMode::TestRange && !bHasMove && !bExplicitAttackOrder && !bGuardOrder);
        if (Found && (IsBuilding() || !bHasMove || bAttackMove || bInDugout))
        {
            const float D = static_cast<float>(FVector::Dist2D(Found->GetActorLocation(), GetActorLocation())) - Found->GetSelectRadius();
            if (D <= RangeUU() || (!IsBuilding() && !bInDugout && !bTestRangeIdleHold)) { AttackTarget = Found; T = Found; }
        }
        else if (Found && bHasMove && bHasIndependentTurret)
        {
            const float D = static_cast<float>(FVector::Dist2D(Found->GetActorLocation(), GetActorLocation())) - Found->GetSelectRadius();
            if (D <= RangeUU())
            {
                // Persist moving fire-on-the-move target across ScanTimer intervals so turret NEVER whips back to 0 deg at 3 Hz!
                TransientTurretTarget = Found;
                TransientTurretHoldTimer = 1.6f;
                UpdateTurretAim(Dt, Found->GetActorLocation(), true);
                if (Cooldown <= 0.f) FireAt(Found);
                return;
            }
        }
    }

    // Hold transient moving turret target smoothly between 0.30s ScanTimer ticks (fixes 3 Hz turret whip bug!)
    if (!T && bHasIndependentTurret && TransientTurretHoldTimer > 0.f)
    {
        AWW3Entity* TransT = TransientTurretTarget.Get();
        if (TransT && TransT->IsAlive())
        {
            const float TransDist = static_cast<float>(FVector::Dist2D(TransT->GetActorLocation(), GetActorLocation())) - TransT->GetSelectRadius();
            if (TransDist <= RangeUU() * 1.15f)
            {
                UpdateTurretAim(Dt, TransT->GetActorLocation(), true);
                if (TransDist <= RangeUU() && Cooldown <= 0.f)
                {
                    FireAt(TransT);
                }
                return;
            }
        }
        TransientTurretTarget.Reset();
        TransientTurretHoldTimer = 0.f;
    }

    // Cross-Universe Entity -> Mass Combat: if no nearer AWW3Entity target, engage nearest enemy Mass unit in range!
    if (!T)
    {
        UWorld* W = GetWorld();
        if (UWW3MassBattleSubsystem* MassSys = W ? W->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
        {
            if (IsBuilding() || !bHasMove || bAttackMove || bInDugout || bHasIndependentTurret)
            {
                uint32 MassTargetId = 0;
                FVector MassTargetPos = FVector::ZeroVector;
                if (MassSys->FindNearestEnemyMassUnit(GetActorLocation(), Team, RangeUU(), MassTargetId, MassTargetPos))
                {
                    if ((bAttackMove || bGuardOrder) && !IsBuilding() && !IsJetAircraft() && !IsSuicideDrone())
                    {
                        bEngagingMassTarget = true;
                    }
                    UpdateTurretAim(Dt, MassTargetPos, true);
                    FaceTargetHullIfStationary(MassTargetPos);
                    if (Cooldown <= 0.f)
                    {
                        FireAtPoint(MassTargetPos, false);
                    }
                    return;
                }
            }
        }
        UpdateTurretAim(Dt, FVector::ZeroVector, false);
        return;
    }

    // Dynamic target re-evaluation every 1.2s while engaged (switches cleanly to higher-priority flanker/armor threat!)
    if (T && !bExplicitAttackOrder && !bForceFireEntity && !bForceFireGround)
    {
        TargetReevalTimer -= Dt;
        if (TargetReevalTimer <= 0.f)
        {
            TargetReevalTimer = 1.2f;
            if (AWW3Entity* Better = FindTarget(); Better && Better != T)
            {
                const float CurD = static_cast<float>(FVector::Dist2D(T->GetActorLocation(), GetActorLocation())) - T->GetSelectRadius();
                const float NewD = static_cast<float>(FVector::Dist2D(Better->GetActorLocation(), GetActorLocation())) - Better->GetSelectRadius();
                const float CurScore = ScoreTargetPriority(T, CurD, T->IsBuilding(), T->Def.Category);
                const float NewScore = ScoreTargetPriority(Better, NewD, Better->IsBuilding(), Better->Def.Category);
                if (NewScore + 400.f < CurScore)
                {
                    AttackTarget = Better;
                    T = Better;
                }
            }
        }
    }

    TransientTurretTarget = T;
    TransientTurretHoldTimer = 1.2f;
    UpdateTurretAim(Dt, T->GetActorLocation(), true);

    // Autonomous Drone Carrier behavior: NEVER shoot bullets out of truck hull — hold standoff range & deploy real 5x Shahed waves!
    if (IsDroneCarrierUnit())
    {
        const float CarrierDist = static_cast<float>(FVector::Dist2D(T->GetActorLocation(), GetActorLocation()));
        const float StandOffR = FMath::Max(RangeUU(), 4800.f);
        if (CarrierDist <= StandOffR)
        {
            if (CarrierDist < 2800.f && !bHasMove && StandoffKiteCooldown <= 0.f)
            {
                StandoffKiteCooldown = 2.0f;
                const FVector Away = (GetActorLocation() - T->GetActorLocation()).GetSafeNormal2D();
                if (!Away.IsNearlyZero())
                {
                    MoveTarget = GetActorLocation() + Away * 1100.f;
                    bHasMove = true;
                    bAttackMove = false;
                    RequestPathTo(MoveTarget, false);
                }
            }
            if (DroneCarrierWaveCooldown <= 0.f && GM)
            {
                FString DummyMsg;
                if (GM->LaunchDroneWave5x(this, T->GetActorLocation(), &DummyMsg))
                {
                    DroneCarrierWaveCooldown = FMath::FRandRange(16.f, 20.f);
                    RecoilAlpha = 1.f;
                    Suspension.PitchVel += 12.f;
                    if (FApp::CanEverRender())
                    {
                        GM->SpawnSmokePuff(GetActorLocation() + FVector(0.f, 0.f, VisualHeight * 0.9f), 160.f, 1.5f);
                    }
                }
                else
                {
                    DroneCarrierWaveCooldown = 4.0f;
                }
            }
        }
        return;
    }

    // Autonomous Wounded Tank Smoke & Reverse Withdrawal (< 35% HP under fire without explicit move order)
    if (!IsBuilding() && Def.Category == EWW3Category::Vehicle && !bWoundedAutoWithdrew && !bHasMove
        && !bExplicitAttackOrder && !bPlayerRetreating && Stance != EWW3TacticalStance::Armored
        && (Def.Cls == TEXT("tank") || Def.Cls == TEXT("ifv") || Def.Key == TEXT("super_tank") || Def.Key == TEXT("overlord")))
    {
        const float NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
        if (GetHealthRatio() < 0.35f && LastHitTime > 0.f && (NowSec - LastHitTime) <= 4.0f)
        {
            bWoundedAutoWithdrew = true;
            TryPopSmoke();
            const FVector Away = (GetActorLocation() - T->GetActorLocation()).GetSafeNormal2D();
            if (!Away.IsNearlyZero())
            {
                const float PullDist = FMath::FRandRange(650.f, 900.f);
                MoveTarget = FVector(
                    FMath::Clamp(static_cast<float>(GetActorLocation().X + Away.X * PullDist), -21200.f, 21200.f),
                    FMath::Clamp(static_cast<float>(GetActorLocation().Y + Away.Y * PullDist), -14800.f, 14800.f),
                    BaseZ);
                bHasMove = true;
                bAttackMove = false;
                ShootScootReverseTimer = 5.5f;
                RequestPathTo(MoveTarget, false);
            }
        }
    }

    // Smart Standoff Kiting for fragile long-range specialists (sniper, at, atk, arty, mlrs, dcarrier)
    if (IsStandoffFragileUnit() && !bHasMove && !bExplicitAttackOrder && !bInDugout && !bInGarrison && StandoffKiteCooldown <= 0.f)
    {
        const float CurRng = RangeUU();
        const float DistToThreat = static_cast<float>(FVector::Dist2D(T->GetActorLocation(), GetActorLocation())) - T->GetSelectRadius();
        if (CurRng > 300.f && DistToThreat < CurRng * 0.42f)
        {
            const FVector Away = (GetActorLocation() - T->GetActorLocation()).GetSafeNormal2D();
            if (!Away.IsNearlyZero())
            {
                StandoffKiteCooldown = 2.0f;
                const float KiteStep = FMath::Clamp(CurRng * 0.78f - DistToThreat, 260.f, 1100.f);
                MoveTarget = FVector(
                    FMath::Clamp(static_cast<float>(GetActorLocation().X + Away.X * KiteStep), -21200.f, 21200.f),
                    FMath::Clamp(static_cast<float>(GetActorLocation().Y + Away.Y * KiteStep), -14800.f, 14800.f),
                    BaseZ);
                bHasMove = true;
                bAttackMove = false;
                RequestPathTo(MoveTarget, false);
            }
        }
    }
    if (Team == 0 && Def.Category == EWW3Category::Infantry && TankSpottedBarkCooldown <= 0.f
        && T->Def.Category == EWW3Category::Vehicle
        && (T->Def.Armor == TEXT("heavy") || T->Def.Cls == TEXT("tank") || T->Def.Cls == TEXT("ifv")))
    {
        TankSpottedBarkCooldown = 25.f;
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayBarkByName(FactionKey, TEXT("tank"), T->GetActorLocation(), static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.95f);
        }
    }
    const float D = FVector::Dist2D(T->GetActorLocation(), GetActorLocation()) - T->GetSelectRadius();
    const float EffectiveRange = (Def.Category == EWW3Category::Infantry && InfantryKit == EWW3InfantryKit::AntiDrone && T->IsDroneAircraft())
        ? FMath::Max(RangeUU(), 1800.f)
        : RangeUU();
    const float MinRngUU = (Def.MinRange > 0.f && GM) ? (Def.MinRange * GM->UUPerSimPx) : 0.f;
    if (D > EffectiveRange)
    {
        const bool bTestRangeHoldPos = (GM && GM->MatchMode == EWW3MatchMode::TestRange && !bExplicitAttackOrder && !bAttackMove && !bGuardOrder);
        if (IsBuilding() || bInDugout || bTestRangeHoldPos) AttackTarget = nullptr;
        return;
    }
    if (MinRngUU > 0.f && D < MinRngUU)
    {
        // Buildings / dug-in / immobile units drop target; mobile artillery/mortars keep AttackTarget so TickMovement backs out to firing distance!
        if (!bExplicitAttackOrder && (IsBuilding() || bInDugout || Def.Speed <= 0.f))
        {
            AttackTarget = nullptr;
        }
        return;
    }
    if (GM && GM->DoesSmokeBlockLineOfFire(GetActorLocation(), T->GetActorLocation(), Def.Weapon.Type))
    {
        if (!bExplicitAttackOrder) AttackTarget = nullptr;
        return;
    }

    // Realistic combat facing rules — NEVER snap-spin vehicle hulls or jets at 540 deg/s!
    FaceTargetHullIfStationary(T->GetActorLocation());
    if (IsJetAircraft() && Def.Key != TEXT("ac130"))
    {
        // Fighter jets release ordnance only during straight-in attack passes (AC-130 fires broadside during pylon orbit!)
        const FVector ToT2D = (T->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
        const bool bJetAligned = !ToT2D.IsNearlyZero() && FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToT2D) > 0.35f;
        if (JetBreakawayTimer > 0.f || !bJetAligned)
        {
            return;
        }
    }
    if (Cooldown <= 0.f) FireAt(T);
}

void AWW3Entity::DetonateKamikaze(const FVector& ImpactLoc, AWW3Entity* DirectTarget)
{
    if (bDead || !GM) return;
    UWorld* W = GetWorld();

    // Compute authentic single-use warhead damage honoring faction/doctrine/veterancy/upgrade multipliers
    const FWW3FactionDef* F = GM->GetFaction(FactionKey);
    const FWW3TeamState* TeamSt = GM->GetTeamConst(Team);
    float UpgDmg = TeamSt ? TeamSt->UpgradeDamageMult : 1.f;
    if (TeamSt)
    {
        UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.AllDamageMult);
        UpgDmg *= FMath::Max(0.5f, TeamSt->ActiveMods.MomentumDmgMult);
        UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.AirDamageMult);
        if (TeamSt->ActivePosture == EWW3StrategicPosture::Blitz) UpgDmg *= 1.10f;
        if (TeamSt->PermanentPlan == EWW3BattlePlan::DeepStrikeDoctrine) UpgDmg *= 1.18f;
        if (!TeamSt->bCommanderLost && F) UpgDmg *= (1.f + F->Commander.DmgBonus);
    }
    const float VetDmg = WW3CombatRules::GetVetDamageMult(VetRank);
    const float BaseWarheadDmg = FMath::Max(120.f, Def.Weapon.Damage) * (F ? F->DamageMod : 1.f) * UpgDmg * VetDmg;
    const float SplashSim = (Def.Weapon.Splash > 0.f) ? Def.Weapon.Splash : 65.f;
    const float SplashRadiusUU = FMath::Clamp(SplashSim * GM->UUPerSimPx, 650.f, 760.f);
    const float SplashRadiusSq = SplashRadiusUU * SplashRadiusUU;

    // 1. Direct contact hit (honors directional armor, cover, Iron Dome, APS, SlatCage, MineRoller & kill XP/Momentum!)
    if (DirectTarget && IsValid(DirectTarget) && DirectTarget->IsAlive() && DirectTarget != this)
    {
        const FName DirectArmor = DirectTarget->Def.Category == EWW3Category::Aircraft
            ? FName(TEXT("air"))
            : (DirectTarget->IsBuilding() ? FName(TEXT("bld")) : DirectTarget->Def.Armor);
        const float DirectDmg = BaseWarheadDmg * GM->DamageMultiplier(TEXT("boom"), DirectArmor);
        FVector ImpactDir = (DirectTarget->GetActorLocation() - GetActorLocation()).GetSafeNormal();
        if (ImpactDir.IsNearlyZero()) ImpactDir = FVector(0.f, 0.f, -1.f);
        DirectTarget->ApplyHit(DirectDmg, this, TEXT("boom"), ImpactDir);
    }

    // 2. AoE explosive splash (650-720 UU, honoring damage matrix, armor/cover & Battle-mode 0.5x friendly fire!)
    TArray<AWW3Entity*> SplashVictims;
    GM->QueryEntitiesInRadius(ImpactLoc, SplashRadiusUU, SplashVictims);
    for (AWW3Entity* E : SplashVictims)
    {
        if (!IsValid(E) || E == this || E == DirectTarget || !E->IsAlive()) continue;
        const float DistFrac = FMath::Clamp(static_cast<float>(FVector::Dist2D(E->GetActorLocation(), ImpactLoc)) / FMath::Max(1.f, SplashRadiusUU), 0.f, 1.f);
        const float Falloff = FMath::Lerp(0.85f, 0.35f, DistFrac);
        const FName VicArmor = E->Def.Category == EWW3Category::Aircraft
            ? FName(TEXT("air"))
            : (E->IsBuilding() ? FName(TEXT("bld")) : E->Def.Armor);
        const float SplashDmg = BaseWarheadDmg * GM->DamageMultiplier(TEXT("boom"), VicArmor) * Falloff;
        const FVector SplashDir = (E->GetActorLocation() - ImpactLoc).GetSafeNormal();
        if (GM->AreEnemies(Team, E->Team))
        {
            E->ApplyHit(SplashDmg, this, TEXT("boom"), SplashDir);
        }
        else if (GM->MatchMode == EWW3MatchMode::Battle && !E->IsBuilding())
        {
            E->ApplyHit(SplashDmg * WW3CombatRules::SplashFriendlyFireMult, this, TEXT("boom"), SplashDir);
        }
    }

    // 3. Cross-Universe Mass unit splash & destructible CoverProps
    if (W)
    {
        if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
        {
            MassSys->ApplyExternalDamageInRadius(ImpactLoc, SplashRadiusUU, BaseWarheadDmg, Team, MapWeaponToMassClass(TEXT("boom")));
        }
    }
    if (GM->CoverProps.Num() > 0)
    {
        TArray<AWW3CoverPropActor*, TInlineAllocator<16>> HitProps;
        for (AWW3CoverPropActor* Prop : GM->CoverProps)
        {
            if (IsValid(Prop) && FVector::DistSquared2D(Prop->GetActorLocation(), ImpactLoc) < SplashRadiusSq)
            {
                HitProps.Add(Prop);
            }
        }
        for (AWW3CoverPropActor* Prop : HitProps)
        {
            if (IsValid(Prop)) Prop->ApplyExplosiveDamage(BaseWarheadDmg * 0.65f);
        }
    }

    // 4. Multi-layered kamikaze impact VFX + Mach shockwave + persistent ground crater + explosion audio!
    const EWW3VfxSurface ImpactSurf = (DirectTarget && DirectTarget->Def.Category == EWW3Category::Vehicle)
        ? EWW3VfxSurface::Metal
        : ((DirectTarget && DirectTarget->IsBuilding()) ? EWW3VfxSurface::Concrete : EWW3VfxSurface::Sand);
    if (UWW3VfxDirector* VfxDir = W ? W->GetSubsystem<UWW3VfxDirector>() : nullptr)
    {
        VfxDir->PlayExplosion(EWW3VfxExplosionSize::Large, ImpactLoc, ImpactSurf);
    }
    GM->SpawnImpactFX(ImpactLoc, 460.f, FLinearColor(1.f, 0.46f, 0.08f, 1.f), 1.35f);
    GM->SpawnMachShockwaveFX(ImpactLoc, EWW3OrdnanceKind::CruiseMissile);
    GM->ApplyExplosionShockwaveToNearby(ImpactLoc, FMath::Max(680.f, SplashRadiusUU * 1.25f), FMath::Clamp(BaseWarheadDmg * 0.28f, 24.f, 75.f));

    const float CraterR = FMath::Clamp(SplashRadiusUU * 0.42f, 220.f, 320.f);
    GM->SpawnImpactCrater(ImpactLoc, CraterR);
    if (W)
    {
        if (UWW3TerritorySubsystem* TerritorySys = W->GetSubsystem<UWW3TerritorySubsystem>())
        {
            TerritorySys->RegisterCrater(ImpactLoc, CraterR);
        }
        if (UWW3AISubsystem* LAI = W->GetSubsystem<UWW3AISubsystem>())
        {
            LAI->StampCombatHeat(ImpactLoc, 1.6f);
        }
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->ReportCombatEvent(0.28f);
            Aud->PlayExplosion(IsFPVDrone() ? EWW3ExplosionSize::Medium : EWW3ExplosionSize::Large, ImpactLoc, 1.0f);
        }
    }
    GM->RecordSoundtrackStrike(ImpactLoc);

    // 5. Immediately destroy the single-use suicide drone cleanly (stop buzz loop, prune router, notify GameMode!)
    Ammo = 0.f;
    Health = 0.f;
    bDead = true;
    bKamikazeDiving = false;
    ClearWaypointQueue();
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bEngagingMassTarget = false;
    RepairBuildingTarget.Reset();
    AttackTarget = nullptr;
    StopDroneBuzzAudio();
    DetachEngineAudioLoop();
    SetSelected(false);
    if (UniqueEntityId != 0 && W)
    {
        if (UWW3CommandRouterSubsystem* Router = W->GetSubsystem<UWW3CommandRouterSubsystem>())
        {
            Router->PruneDeadHandle(UniqueEntityId);
        }
    }
    GM->OnEntityDied(this, nullptr);
    SetActorEnableCollision(false);
    if (SelectRing)     SelectRing->SetVisibility(false);
    if (CoverRing)      CoverRing->SetVisibility(false);
    if (LeaderAuraRing) LeaderAuraRing->SetVisibility(false);
    SetActorHiddenInGame(true);
    SetLifeSpan(0.1f);
}

void AWW3Entity::FireAt(AWW3Entity* T)
{
    if (!T || !GM) return;
    // Failsafe: one-way "boom" kamikaze munitions ALWAYS self-detonate on impact instead of firing projectiles!
    if (Def.Weapon.Type == TEXT("boom") || IsSuicideDrone())
    {
        const FVector ImpactLoc = T->GetActorLocation() + FVector(0.f, 0.f, 40.f);
        SetActorLocation(ImpactLoc);
        DetonateKamikaze(ImpactLoc, T);
        return;
    }
    if (IsDroneCarrierUnit())
    {
        // Failsafe: Drone Carriers never fire hull bullets/missiles
        return;
    }
    // FPV Drone Team (fpvt): launch real mini flying FPV Kamikaze Drone entity (85 cm) on cooldown!
    if (Def.Key == TEXT("fpvt") && FPVLaunchCooldown <= 0.f)
    {
        FPVLaunchCooldown = 8.5f;
        const FVector LaunchPos = GetActorLocation() + GetActorForwardVector().GetSafeNormal2D() * 95.f + FVector(0.f, 0.f, 180.f);
        AWW3Entity* SpawnedFPV = GM->SpawnEntity(Team, TEXT("drone"), false, LaunchPos, true);
        if (!SpawnedFPV)
        {
            SpawnedFPV = GM->SpawnEntity(Team, TEXT("shahed"), false, LaunchPos, true);
        }
        if (SpawnedFPV)
        {
            SpawnedFPV->SetActorScale3D(FVector(0.45f));
            SpawnedFPV->OrderAttack(T);
            Cooldown = FMath::Max(2.2f, Def.Weapon.CooldownSec);
            if (FApp::CanEverRender())
            {
                GM->SpawnSmokePuff(LaunchPos, 65.f, 0.9f);
            }
            return;
        }
    }
    if (IsJetAircraft() && Def.Key != TEXT("ac130"))
    {
        JetBreakawayTimer = 3.2f;
    }
    UWorld* W = GetWorld();
    const bool bEmptyAmmoFallback = (Def.Category == EWW3Category::Infantry && IsOutOfAmmo());
    if (GM->MatchMode != EWW3MatchMode::TestRange && !GM->bGodInfAmmo && MaxAmmo > 0.f)
    {
        Ammo = FMath::Max(0.f, Ammo - 1.f);
    }

    const FWW3FactionDef* F = GM->GetFaction(FactionKey);
    const FWW3TeamState* TeamSt = GM->GetTeamConst(Team);
    float UpgDmg = TeamSt ? TeamSt->UpgradeDamageMult : 1.f;
    if (TeamSt)
    {
        UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.AllDamageMult);
        UpgDmg *= FMath::Max(0.5f, TeamSt->ActiveMods.MomentumDmgMult);
        if (Def.Category == EWW3Category::Infantry)      UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.InfantryDamageMult);
        else if (Def.Category == EWW3Category::Vehicle)  UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.VehicleDamageMult);
        else if (Def.Category == EWW3Category::Aircraft) UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.AirDamageMult);
        if (Def.Cls == TEXT("at") || Def.Weapon.Type == TEXT("at") || Def.Weapon.Type == TEXT("rocket"))
        {
            UpgDmg *= FMath::Max(0.5f, TeamSt->ActiveMods.AntiTankDamageMult);
        }
        if (Def.Cls == TEXT("arty") || Def.Weapon.Type == TEXT("arty") || Def.Weapon.Type == TEXT("rocket"))
        {
            UpgDmg *= FMath::Max(0.5f, TeamSt->ActiveMods.ArtilleryDamageMult);
        }
        if (T && (T->Def.Armor == TEXT("heavy") || T->Def.Category == EWW3Category::Vehicle || T->IsBuilding()))
        {
            UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.ArmorPenMult);
        }
        if (TeamSt->bTechTotalWar && Def.Category == EWW3Category::Infantry) UpgDmg *= 1.15f;
        if (TeamSt->ActivePosture == EWW3StrategicPosture::Blitz) UpgDmg *= 1.10f;
        if (TeamSt->PermanentPlan == EWW3BattlePlan::DeepStrikeDoctrine && (Def.Category == EWW3Category::Aircraft || Def.Cls == TEXT("arty"))) UpgDmg *= 1.18f;
        if (!TeamSt->bCommanderLost && F) UpgDmg *= (1.f + F->Commander.DmgBonus);
    }
    if (Def.Category == EWW3Category::Infantry)
    {
        if (InfantryKit == EWW3InfantryKit::Thermobaric
            && (T->IsGarrisoned() || T->CurrentCover == EWW3CoverLevel::Garrison || T->Def.Key == TEXT("bunker") || T->Def.Key == TEXT("fort")))
        {
            UpgDmg *= 1.45f;
        }
        else if (InfantryKit == EWW3InfantryKit::AntiTank && T->Def.Armor == TEXT("heavy"))
        {
            UpgDmg *= 1.35f;
        }
    }
    if (RoofTurret == EWW3RoofTurret::Bunker) UpgDmg *= 1.25f;
    if (Stance == EWW3TacticalStance::Ambush && bAmbushFirstShotReady)
    {
        UpgDmg *= WW3CombatRules::AmbushFirstShotMult;
        bAmbushFirstShotReady = false;
        GM->PushFloatingCombatText(TEXT("AMBUSH +50%!"), T->GetActorLocation() + FVector(0, 0, T->VisualHeight + 80.f), FLinearColor(0.98f, 0.86f, 0.24f, 1.f), 1.5f);
    }
    const float VetDmg = WW3CombatRules::GetVetDamageMult(VetRank);

    // High Ground elevation advantage (+15% downhill, -10% uphill)
    const float Dz = GetActorLocation().Z - T->GetActorLocation().Z;
    float ElevMult = 1.f;
    if (Def.Category != EWW3Category::Aircraft && T->Def.Category != EWW3Category::Aircraft)
    {
        if (Dz > 120.f) ElevMult = 1.15f;
        else if (Dz < -120.f) ElevMult = 0.90f;
    }

    const float FireRateK = FWW3CombatMechanics::GetSuppressionFireRateMultiplier(GetSuppressionState());
    Cooldown = FMath::Max(0.15f, Def.Weapon.CooldownSec) / FMath::Max(0.25f, FireRateK);
    if (CommissarAuraTimer > 0.f) Cooldown /= 1.20f;
    if (RaidLeadAuraTimer > 0.f)  Cooldown /= 1.15f;
    if (EWJammedTimer > 0.f)      Cooldown *= 1.33f;
    if (TeamSt)
    {
        Cooldown *= FMath::Clamp(TeamSt->ActiveMods.MomentumRofCooldownMult, 0.5f, 1.5f);
        if (Def.Category == EWW3Category::Vehicle)
        {
            Cooldown *= FMath::Clamp(TeamSt->ActiveMods.VehicleReloadMult, 0.5f, 1.5f);
        }
    }
    if (!IsBuilding() && Def.Category == EWW3Category::Vehicle && HasVehicleCrit(EWW3VehicleCritType::MainGunDestroyed))
    {
        Cooldown *= WW3CombatRules::TurretJammedCooldownMult;
    }
    if (bEmptyAmmoFallback)
    {
        const FString WL = Def.Weapon.Type.ToString().ToLower();
        const bool bGunOrSnipe = (WL == TEXT("gun") || WL == TEXT("snipe") || WL == TEXT("rifle") || WL == TEXT("sniper") || WL == TEXT("mg"));
        if (bGunOrSnipe)
        {
            UpgDmg *= WW3CombatRules::EmptyAmmoInfGunDmgMult;
            Cooldown *= WW3CombatRules::EmptyAmmoInfGunCooldownMult;
        }
        else
        {
            UpgDmg *= WW3CombatRules::EmptyAmmoInfOtherDmgMult;
        }
    }
    RecoilAlpha = 1.f;
    TurretRecoilAlpha = 1.f;
    // Inject physically accurate cannon recoil pitch & roll proportional to shot bearing relative to vehicle hull!
    if (Def.Category == EWW3Category::Vehicle)
    {
        const FVector ShotDir2D = (T->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
        const float FwdDot = FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ShotDir2D);
        const float RightDot = FVector::DotProduct(GetActorRightVector().GetSafeNormal2D(), ShotDir2D);
        Suspension.PitchVel += FwdDot * VehiclePhys.CannonRecoilPitch * 9.8f;
        Suspension.RollVel  += -RightDot * VehiclePhys.CannonRecoilPitch * 8.0f;
        Suspension.HeaveVel -= 32.f;
        const bool bHasHeavyMainGun =
            Def.Cls == TEXT("tank") || Def.Cls == TEXT("arty") || Def.Cls == TEXT("ifv") || Def.Cls == TEXT("mlrs")
            || Def.Key == TEXT("tank") || Def.Key == TEXT("mbt") || Def.Key == TEXT("ifv") || Def.Key == TEXT("arty")
            || Def.Weapon.Type == TEXT("tank") || Def.Weapon.Type == TEXT("cannon") || Def.Weapon.Type == TEXT("arty") || Def.Weapon.Type == TEXT("ap");
        if (bIsHeavySPGHowitzer)
        {
            Suspension.PitchVel += FwdDot * VehiclePhys.CannonRecoilPitch * 4.5f;
            Suspension.HeaveVel -= 22.f;
            FireRecoilDuration = 0.56f;
            FireRecoilKickDeg = 6.2f;
            FireRecoilTimer = 0.56f;
        }
        else if (bHasHeavyMainGun)
        {
            FireRecoilDuration = 0.42f;
            FireRecoilKickDeg = 4.8f;
            FireRecoilTimer = 0.42f;
        }
    }

    // Shoot & Scoot stance: after firing, pop defensive smoke if available & reverse 650 UU!
    if (Stance == EWW3TacticalStance::ShootAndScoot && !IsBuilding() && ShootScootReverseTimer <= 0.f)
    {
        ShootScootReverseTimer = 8.f;
        TryPopSmoke();
        const FVector Away = (GetActorLocation() - T->GetActorLocation()).GetSafeNormal2D();
        if (!Away.IsNearlyZero())
        {
            MoveTarget = GetActorLocation() + Away * 650.f;
            bHasMove = true;
            bAttackMove = false;
        }
    }

    float MoraleDmgMult = 1.f;
    if (UWW3MoraleSubsystem* MorSub = W ? W->GetSubsystem<UWW3MoraleSubsystem>() : nullptr)
    {
        const EWW3MoraleDoctrine Doc = F ? UWW3MoraleSubsystem::ResolveDoctrine(F->Morale.Key) : EWW3MoraleDoctrine::Professional;
        const int32 Fallen = (Doc == EWW3MoraleDoctrine::Zealous) ? MorSub->CountRecentFriendlyCasualtiesNear(Team, GetActorLocation()) : 0;
        bool bInAura = false;
        if (AWW3Entity* Ldr = GM->FindLeader(Team))
        {
            bInAura = FVector::DistSquared2D(Ldr->GetActorLocation(), GetActorLocation()) <= FMath::Square(3200.f);
        }
        float BuffDmg = 0.f; bool bFearless = false;
        MorSub->IsTeamLocationBuffed(Team, GetActorLocation(), BuffDmg, bFearless);
        MoraleDmgMult = MorSub->GetMoraleDamageMultiplier(Doc, GetMoraleRatio(), Fallen, bInAura, bFearless) + BuffDmg;
    }

    const float CoverAttackBonus = (CurrentCover != EWW3CoverLevel::None && !bHasMove) ? 1.15f : 1.f;
    const FName ArmorClass = T->Def.Category == EWW3Category::Aircraft ? FName(TEXT("air")) : (T->IsBuilding() ? FName(TEXT("bld")) : T->Def.Armor);
    const float Dmg = Def.Weapon.Damage * GM->DamageMultiplier(Def.Weapon.Type, ArmorClass) * (F ? F->DamageMod : 1.f) * UpgDmg * VetDmg * ElevMult * GM->CurrentWeather.Acc * MoraleDmgMult * CoverAttackBonus;
    ShotCounter += 1.f;

    const FVector AimDir2D = (T->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
    FVector FwdDir = AimDir2D.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : AimDir2D;
    FVector Muzzle = (Def.Category == EWW3Category::Vehicle)
        ? (GetActorLocation() + FwdDir * (VisualRadius * 0.85f) + FVector(0.f, 0.f, VisualHeight * 0.62f))
        : (GetActorLocation() + FwdDir * (VisualRadius * 0.80f) + FVector(0.f, 0.f, VisualHeight * 0.56f));
    if (bHasIndependentTurret && TurretPivot)
    {
        const FVector BarrelFwd = TurretPivot->GetForwardVector().GetSafeNormal2D();
        if (!BarrelFwd.IsNearlyZero()) FwdDir = BarrelFwd;
        Muzzle = TurretPivot->GetComponentLocation() + FwdDir * (VisualRadius * 0.92f) + FVector(0.f, 0.f, VisualHeight * 0.16f);
    }
    int32 InfShooterIdx = INDEX_NONE;
    if (bInGarrison)
    {
        const float GarR = GarrisonedBuilding.IsValid() ? FWW3CombatMechanics::GetActorFootprintRadiusUU(GarrisonedBuilding.Get()) : VisualRadius;
        Muzzle = GetActorLocation() + FwdDir * (GarR * 0.55f) + FVector(0.f, 0.f, WW3CombatConst::GarrisonMuzzleHeightUU);
    }
    else if (Def.Category == EWW3Category::Infantry && SquadPivots.Num() > 0)
    {
        if (IsHeroUnit())
        {
            LeaderCommandGestureTimer = FMath::Max(LeaderCommandGestureTimer, 0.85f);
        }
        const int32 AliveN = FMath::Clamp(Def.IsSingleModelInfantry() ? 1 : GetAliveSquadMembers(), 1, SquadPivots.Num());
        const int32 ShooterIdx = FMath::FloorToInt(ShotCounter) % AliveN;
        if (SquadPivots.IsValidIndex(ShooterIdx) && SquadPivots[ShooterIdx])
        {
            InfShooterIdx = ShooterIdx;
            SoldierRecoilAlpha[ShooterIdx] = 1.f;
            if (InfantryVisualHandles.IsValidIndex(ShooterIdx) && InfantryVisualHandles[ShooterIdx] != INDEX_NONE && W)
            {
                if (UWW3InfantryVisualSubsystem* InfSys = W->GetSubsystem<UWW3InfantryVisualSubsystem>())
                {
                    InfSys->NotifySoldierFired(InfantryVisualHandles[ShooterIdx]);
                }
            }
            if (ShooterIdx >= 0 && ShooterIdx < 4)
            {
                InfantryMemberShotCount[ShooterIdx] += 1;
                if (InfantryMemberShotCount[ShooterIdx] >= 12)
                {
                    InfantryMemberShotCount[ShooterIdx] = 0;
                    if (UWW3AudioSubsystem* ReloadAud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
                    {
                        ReloadAud->PlayInfantryReload(GetActorLocation());
                    }
                }
            }
            const bool bShooterCrouched = bInDugout || (CurrentCover != EWW3CoverLevel::None) || IsSuppressed() || (Stance == EWW3TacticalStance::Ambush);
            const float RifleZ = IsPinned() ? 32.f : (bShooterCrouched ? 76.f : 108.f);
            Muzzle = SquadPivots[ShooterIdx]->GetComponentLocation() + FwdDir * 58.f + FVector(0.f, 0.f, RifleZ);
        }
    }

    // Lead moving targets & scale scatter/accuracy by range band, cover, suppression & movement
    const FVector2D TargetVel2D = T->GetVelocity2D();
    const float EstDist = FVector::Dist2D(Muzzle, T->GetActorLocation());
    const float LeadSec = FMath::Clamp(EstDist / 8500.f, 0.f, 0.45f);
    const bool bShooterMovingNow = (!bInGarrison && (bHasMove || CurrentVel2D.SizeSquared() > 625.f));
    const float AccMultBase = FWW3CombatMechanics::ComputeAccuracyMultiplier(
        EstDist, RangeUU(), T->CurrentCover, GetSuppressionState(),
        bShooterMovingNow, (Def.Category == EWW3Category::Vehicle && bHasIndependentTurret));
    const float AccMult = FMath::Clamp(
        AccMultBase * ((SpottedAccuracyBuffTimer > 0.f) ? 1.15f : 1.0f) * ((EWJammedTimer > 0.f) ? 0.75f : 1.0f),
        0.15f, 1.50f);
    const float ScatterRad = FMath::Clamp(WW3CombatConst::BaseScatterUU / FMath::Max(0.22f, AccMult), 30.f, 240.f);
    const float ScatterX = AWW3GameMode::SimRandRange(W, -ScatterRad, ScatterRad);
    const float ScatterY = AWW3GameMode::SimRandRange(W, -ScatterRad, ScatterRad);
    const FVector HitLoc = T->GetActorLocation() + FVector(TargetVel2D.X * LeadSec + ScatterX, TargetVel2D.Y * LeadSec + ScatterY, 55.f);
    const bool bHeavy = (Def.Category != EWW3Category::Infantry) || (Def.Weapon.Splash > 15.f);
    const bool bAccuracyGraze = (!bHeavy && AWW3GameMode::SimRand01(W) > AccMult);
    float EffectiveShotDmg = bAccuracyGraze ? (Dmg * 0.28f) : Dmg;
    if (Def.Category == EWW3Category::Infantry && InfantryKit == EWW3InfantryKit::AntiDrone && T->IsDroneAircraft() && EstDist <= 1800.f)
    {
        EffectiveShotDmg = FMath::Max(EffectiveShotDmg, T->MaxHealth * 1.15f);
    }
    const FName WepType = Def.Weapon.Type;
    const EWW3WeaponAudioClass WepAudClass = ResolveEntityWeaponAudioClass(Def, WepType, FactionKey);
    const bool bIsArtySplash = (Def.Cls == TEXT("arty") || WepType == TEXT("arty") || WepType == TEXT("rocket"));
    const float SplashBonus = (TeamSt && bIsArtySplash && TeamSt->ActiveMods.ArtilleryRangeMult > 1.01f) ? 1.20f : 1.f;
    const float SplashSim = Def.Weapon.Splash * SplashBonus;
    const int32 MyTeam = Team;
    TWeakObjectPtr<AWW3Entity> WeakSelf(this);
    TWeakObjectPtr<AWW3Entity> WeakTarget(T);
    TWeakObjectPtr<AWW3GameMode> WeakGM(GM);

    // Record artillery/MLRS/mortar shot for Counter-Battery Radar (cbr) detection within 14000 UU!
    if (W && (Def.Cls == TEXT("arty") || Def.Cls == TEXT("mlrs") || Def.Weapon.Type == TEXT("arty") || Def.Weapon.Type == TEXT("rocket") || Def.Key == TEXT("mortar")))
    {
        RecordGlobalArtilleryShot(Team, GetActorLocation(), W->GetTimeSeconds());
    }

    // Wire Infantry Grenade Throwing (NotifySoldierThrow + lobbed arc grenade) against garrisoned buildings / heavy cover within 1200 UU!
    if (Def.Category == EWW3Category::Infantry && !bInGarrison && GrenadeThrowCooldown <= 0.f
        && EstDist <= 1200.f && (T->IsGarrisoned() || T->CurrentCover >= EWW3CoverLevel::Heavy))
    {
        GrenadeThrowCooldown = FMath::FRandRange(10.f, 14.f);
        if (InfShooterIdx != INDEX_NONE && InfantryVisualHandles.IsValidIndex(InfShooterIdx) && W)
        {
            if (UWW3InfantryVisualSubsystem* InfSys = W->GetSubsystem<UWW3InfantryVisualSubsystem>())
            {
                InfSys->NotifySoldierThrow(InfantryVisualHandles[InfShooterIdx]);
            }
        }
        TWeakObjectPtr<AWW3Entity> GrenAtt(this);
        TWeakObjectPtr<AWW3GameMode> GrenGM(GM);
        const int32 GrenTeam = Team;
        GM->SpawnBallisticProjectile(Muzzle + FVector(0.f, 0.f, 20.f), T->GetActorLocation() + FVector(0.f, 0.f, 25.f), TEXT("mortar"), true,
            [GrenAtt, GrenGM, GrenTeam](AWW3ProjectileActor*, const FVector& ImpactPos, const FVector& ImpactDir, bool)
            {
                AWW3GameMode* LGM = GrenGM.Get();
                if (!LGM) return;
                LGM->SpawnImpactFX(ImpactPos, 185.f, FLinearColor(1.0f, 0.56f, 0.14f), 0.72f);
                TArray<AWW3Entity*> BlastVictims;
                LGM->QueryEntitiesInRadius(ImpactPos, 280.f, BlastVictims);
                for (AWW3Entity* Vic : BlastVictims)
                {
                    if (IsValid(Vic) && Vic->IsAlive() && LGM->AreEnemies(GrenTeam, Vic->Team))
                    {
                        Vic->ApplyHit(48.f, GrenAtt.Get(), TEXT("arty"), ImpactDir);
                    }
                }
            },
            nullptr, false);
    }

    // Epic realistic 8-Rocket MLRS Ripple-Fire Salvo (1 immediate + 7 staggered at 0.16s intervals)!
    if (IsRocketMLRSUnit())
    {
        const float RocketDmg = Dmg * 0.28f;
        LaunchSingleMLRSRocket(T->GetActorLocation(), T, RocketDmg, SplashSim, false, 0);
        PendingSalvoCount = 7;
        SalvoDelayTimer = 0.16f;
        SalvoTargetEntity = T;
        SalvoTargetLocation = T->GetActorLocation();
        SalvoRocketDamage = RocketDmg;
        SalvoRocketSplash = SplashSim;
        bSalvoDamageCoverProps = false;
        return;
    }

    // Exact barrel-tip directional muzzle blast + cannon ground-dust kickback + firing audio immediately at shot
    const bool bHeavyCannon = bIsHeavySPGHowitzer
        || ((Def.Category == EWW3Category::Vehicle || Def.Category == EWW3Category::Naval || IsBuilding())
            && (WepType == TEXT("tank") || WepType == TEXT("cannon") || WepType == TEXT("arty") || WepType == TEXT("ap") || WepType == TEXT("bb") || SplashSim >= 18.f));
    const float MuzzleBlastScale = bIsHeavySPGHowitzer
        ? FMath::Clamp(VisualRadius * 0.78f, 185.f, 320.f)
        : (bHeavyCannon ? FMath::Clamp(VisualRadius * 0.54f, 135.f, 250.f) : (bHeavy ? 92.f : 44.f));
    const FVector EffectiveMuzzle = bIsHeavySPGHowitzer
        ? (Muzzle + FVector(0.f, 0.f, VisualHeight * 0.18f))
        : Muzzle;
    if (Def.Category == EWW3Category::Infantry)
    {
        // Cycle 10 + Infantry v2: prefer exact weapon 'muzzle' socket from skeletal subsystem (fallback to pivot height)
        if (IsAlive() && FApp::CanEverRender() && GM->ActiveFXCount < 44)
        {
            const bool bIsATGMInf = (Def.Key == TEXT("at") || Def.Key == TEXT("atgm") || Def.Key == TEXT("rpg") || Def.Key == TEXT("javelin")
                || Def.Cls == TEXT("at") || WepType == TEXT("at") || WepType == TEXT("rocket") || WepType == TEXT("missile") || SplashSim > 15.f);
            FVector InfSparkPos = (InfShooterIdx != INDEX_NONE && SquadPivots.IsValidIndex(InfShooterIdx) && SquadPivots[InfShooterIdx])
                ? (SquadPivots[InfShooterIdx]->GetComponentLocation() + FVector(0.f, 0.f, 125.f) + FwdDir * 75.f)
                : (GetActorLocation() + FVector(0.f, 0.f, 125.f) + GetActorForwardVector() * 75.f);
            FVector InfSparkDir = FwdDir;
            if (InfShooterIdx != INDEX_NONE && InfantryVisualHandles.IsValidIndex(InfShooterIdx) && W)
            {
                if (UWW3InfantryVisualSubsystem* InfSys = W->GetSubsystem<UWW3InfantryVisualSubsystem>())
                {
                    FVector SockLoc, SockDir;
                    if (InfSys->GetSoldierMuzzleWorldLocation(InfantryVisualHandles[InfShooterIdx], SockLoc, SockDir))
                    {
                        InfSparkPos = SockLoc;
                        if (!SockDir.IsNearlyZero()) InfSparkDir = SockDir.GetSafeNormal();
                    }
                }
            }
            GM->SpawnMuzzleBlast(InfSparkPos, InfSparkDir, bIsATGMInf ? 0.75f : 0.35f, false);
        }
    }
    else
    {
        GM->SpawnMuzzleBlast(EffectiveMuzzle, FwdDir, MuzzleBlastScale, bHeavyCannon);
    }
    if (bIsHeavySPGHowitzer)
    {
        // Cycle 7: Heavy 155mm SPG Howitzer high-arc fiery orange muzzle flash + proximity camera micro-shake!
        GM->SpawnImpactFX(EffectiveMuzzle + FwdDir * 28.f, FMath::Clamp(VisualRadius * 0.58f, 145.f, 240.f), FLinearColor(1.0f, 0.44f, 0.08f, 1.f), 0.34f);
        GM->TriggerCameraShake(GetActorLocation(), 0.56f);
    }
    if (bHeavy)
    {
        const FVector KickDustPos = GetActorLocation() + FwdDir * (VisualRadius * 0.6f) + FVector(0.f, 0.f, 16.f);
        UWW3VfxDirector* FireVfxDir = W ? W->GetSubsystem<UWW3VfxDirector>() : nullptr;
        if (FireVfxDir)
        {
            FireVfxDir->SpawnDustPuff(KickDustPos, bIsHeavySPGHowitzer ? 175.f : 118.f, bIsHeavySPGHowitzer ? 1.25f : 0.95f, GM->GetBiomeDustTint());
        }
        else if (UWW3VFXSubsystem* VfxSys = W ? W->GetSubsystem<UWW3VFXSubsystem>() : nullptr; VfxSys && VfxSys->GetLoadedSystemCount() > 0)
        {
            VfxSys->SpawnVehicleDust(KickDustPos, bIsHeavySPGHowitzer ? 1.25f : 0.82f);
        }
        else
        {
            GM->SpawnDustPuff(KickDustPos, bIsHeavySPGHowitzer ? 165.f : 110.f, bIsHeavySPGHowitzer ? 1.15f : 0.85f);
        }
        if (bHeavyCannon && Def.Category == EWW3Category::Vehicle && W && !(GM->bIsAuthoredMap && FireVfxDir))
        {
            // Cycle 6 & 7: Low-altitude muzzle overpressure ground shock-dust ring directly beneath the main-gun barrel!
            const FVector BarrelGroundPos = GetActorLocation() + FwdDir * (VisualRadius * 0.95f) + FVector(0.f, 0.f, 10.f);
            const float BlastDustScale = bIsHeavySPGHowitzer
                ? FMath::Clamp(VisualRadius / 170.f, 1.15f, 1.95f)
                : FMath::Clamp(VisualRadius / 240.f, 0.72f, 1.35f);
            AWW3FXActor::SpawnDustPuff(W, BarrelGroundPos, GM->GetBiomeDustTint(), BlastDustScale, bIsHeavySPGHowitzer ? 0.92f : 0.65f);
        }
    }
    if (W) LastFireTime = W->GetTimeSeconds();
    if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->ReportCombatEvent(bHeavy ? 0.10f : 0.04f);
        Aud->PlayWeaponShot(WepAudClass, EffectiveMuzzle, this, bHeavy ? 1.0f : 0.85f);
    }

    // Launch TRUE Newtonian ballistic / guided projectile: damage, armor ricochet & explosive blast impulse trigger on PHYSICAL IMPACT!
    // Wave 5 Track 3: Destroyer/Frigate (`ship`) & Submarine (`sub`) vertical VLS cold-launch CruiseMissile / SAMGuided vs long-range (>1200 UU) or Air targets!
    const FString NavalKeyL = Def.Key.ToString().ToLower();
    const bool bIsNavalVlsShip = (Def.Category == EWW3Category::Naval)
        && (NavalKeyL == TEXT("ship") || NavalKeyL == TEXT("frigate") || NavalKeyL == TEXT("destroyer") || NavalKeyL == TEXT("cruiser"));
    const bool bIsNavalVlsSub = (Def.Category == EWW3Category::Naval)
        && (Def.bSubmarine || NavalKeyL == TEXT("sub") || Def.Cls == TEXT("sub"));
    const bool bTargetIsAir = (T && T->Def.Category == EWW3Category::Aircraft);
    const bool bUseNavalVLS = (bIsNavalVlsShip || bIsNavalVlsSub) && (EstDist > 1200.f || bTargetIsAir);

    FVector LaunchOrigin = EffectiveMuzzle;
    FName LaunchWepType = WepType;
    bool bFireAntiAir = (Def.bAirOnly || ((Def.Cls == TEXT("aa") || Def.Cls == TEXT("sam") || Def.Key == TEXT("sam")) && Def.Key != TEXT("at") && Def.Key != TEXT("atk")) || bTargetIsAir);
    if (bUseNavalVLS)
    {
        const FVector HullFwd = GetActorForwardVector().GetSafeNormal2D();
        if (bIsNavalVlsSub)
        {
            LaunchOrigin = GetActorLocation() + HullFwd * (VisualRadius * 0.12f) + FVector(0.f, 0.f, 90.f);
        }
        else
        {
            LaunchOrigin = GetActorLocation() + HullFwd * (VisualRadius * 0.42f) + FVector(0.f, 0.f, 115.f);
        }
        LaunchWepType = bTargetIsAir ? FName(TEXT("sam")) : FName(TEXT("missile"));
        bFireAntiAir = bTargetIsAir;
    }

    AWW3ProjectileActor* SpawnedProj = GM->SpawnBallisticProjectile(LaunchOrigin, HitLoc, LaunchWepType, SplashSim >= 22.f || bUseNavalVLS,
        [WeakSelf, WeakTarget, WeakGM, EffectiveShotDmg, WepType, WepAudClass, SplashSim, bHeavy, MyTeam](AWW3ProjectileActor* Proj, const FVector& ImpactPos, const FVector& ImpactDir, bool bHitTerrain)
        {
            AWW3GameMode* LocalGM = WeakGM.Get();
            if (!LocalGM) return;
            AWW3Entity* Att = WeakSelf.Get();
            AWW3Entity* Vic = WeakTarget.Get();
            UWW3AudioSubsystem* LAud = LocalGM->GetWorld() ? LocalGM->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr;

            if (Vic && Vic->IsAlive())
            {
                bool bDeflected = false;
                FVector ReflectDir = FVector::UpVector;
                Vic->ApplyHitWithResult(EffectiveShotDmg, Att, WepType, ImpactDir, false, NAME_None, &bDeflected, &ReflectDir);
                if (LAud)
                {
                    LAud->PlayImpact(WepAudClass, bDeflected ? EWW3ImpactSurface::Metal : ResolveImpactSurfaceForEntity(Vic), ImpactPos, bDeflected ? 1.15f : 0.85f);
                }
                if (bDeflected)
                {
                    if (Proj) Proj->DeflectRicochet(ImpactPos, ReflectDir);
                    LocalGM->SpawnRicochetFX(ImpactPos, ReflectDir);
                    return;
                }
            }
            else if (LAud && !bHeavy)
            {
                LAud->PlayImpact(WepAudClass, EWW3ImpactSurface::Dirt, ImpactPos, 0.72f);
            }

            // Physical explosion FX, scorch crater, blast shockwave impulse & splash damage on arrival!
            LocalGM->SpawnImpactFX(ImpactPos, bHeavy ? 190.f + SplashSim * 3.2f : 72.f, FLinearColor(1.f, 0.56f, 0.14f), bHeavy ? 0.90f : 0.36f);
            if (bHeavy)
            {
                LocalGM->ApplyExplosionShockwaveToNearby(ImpactPos, FMath::Max(380.f, SplashSim * LocalGM->UUPerSimPx * 1.4f), FMath::Clamp(EffectiveShotDmg * 0.25f, 8.f, 65.f));
            }
            if (bHeavy && SplashSim >= 18.f)
            {
                LocalGM->SpawnImpactCrater(ImpactPos, FMath::Clamp(140.f + SplashSim * 2.5f, 155.f, 340.f));
                if (LAud)
                {
                    LAud->PlayExplosion(ResolveExplosionSize(SplashSim), ImpactPos, 0.90f);
                }
                if (UWorld* LW = LocalGM->GetWorld())
                {
                    if (UWW3AISubsystem* LAI = LW->GetSubsystem<UWW3AISubsystem>())
                    {
                        LAI->StampCombatHeat(ImpactPos, 1.2f);
                    }
                }
            }

            // Cross-Universe splash onto Mass units at every ballistic impact!
            if (UWorld* LW = LocalGM->GetWorld())
            {
                if (UWW3MassBattleSubsystem* MassSys = LW->GetSubsystem<UWW3MassBattleSubsystem>())
                {
                    const float MassSplashUU = FMath::Max(SplashSim * LocalGM->UUPerSimPx, 240.f);
                    MassSys->ApplyExternalDamageInRadius(ImpactPos, MassSplashUU, EffectiveShotDmg, MyTeam, MapWeaponToMassClass(WepType));
                }
            }

            if (SplashSim > 0.f)
            {
                const float R = SplashSim * LocalGM->UUPerSimPx;
                const float R2 = R * R;
                // Query O(k) Spatial Hash Grid (zero full-Entities TArray copy!)
                TArray<AWW3Entity*> SplashVictims;
                LocalGM->QueryEntitiesInRadius(ImpactPos, R, SplashVictims);
                for (AWW3Entity* E : SplashVictims)
                {
                    if (!IsValid(E) || E == Vic || !E->IsAlive()) continue;
                    const FVector SplashDir = (E->GetActorLocation() - ImpactPos).GetSafeNormal();
                    if (LocalGM->AreEnemies(MyTeam, E->Team))
                    {
                        E->ApplyHit(EffectiveShotDmg * 0.45f, Att, WepType, SplashDir);
                    }
                    else if (LocalGM->MatchMode == EWW3MatchMode::Battle && !E->IsBuilding() && E != Att)
                    {
                        E->ApplyHit(EffectiveShotDmg * 0.45f * WW3CombatRules::SplashFriendlyFireMult, Att, WepType, SplashDir);
                    }
                }
                if (LocalGM->CoverProps.Num() > 0)
                {
                    TArray<AWW3CoverPropActor*, TInlineAllocator<16>> HitProps;
                    for (AWW3CoverPropActor* Prop : LocalGM->CoverProps)
                    {
                        if (IsValid(Prop) && FVector::DistSquared2D(Prop->GetActorLocation(), ImpactPos) < R2)
                        {
                            HitProps.Add(Prop);
                        }
                    }
                    for (AWW3CoverPropActor* Prop : HitProps)
                    {
                        if (IsValid(Prop)) Prop->ApplyExplosiveDamage(EffectiveShotDmg * 0.4f);
                    }
                }
            }
        },
        T, bFireAntiAir);

    if (bUseNavalVLS)
    {
        if (SpawnedProj)
        {
            SpawnedProj->SetVlsColdLaunch(true, 0.95f);
        }
        if (UWW3AudioSubsystem* VlsAud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            VlsAud->PlayMissileVLSLaunch(LaunchOrigin, bIsNavalVlsSub);
        }
        if (UWW3VfxDirector* VlsVfx = W ? W->GetSubsystem<UWW3VfxDirector>() : nullptr)
        {
            if (bIsNavalVlsSub)
            {
                // White pressurized steam + sea-surface water breach geyser above submarine sail VLS!
                const FVector BreachPos(LaunchOrigin.X, LaunchOrigin.Y, -55.f);
                VlsVfx->SpawnDustPuff(BreachPos, 210.f, 1.85f, FLinearColor(0.88f, 0.96f, 1.0f, 0.92f));
                VlsVfx->SpawnSmokePuff(LaunchOrigin + FVector(0.f, 0.f, 20.f), 175.f, 2.4f, FLinearColor(0.95f, 0.98f, 1.0f, 0.85f));
            }
            else if (bTargetIsAir)
            {
                VlsVfx->SpawnVlsLaunchPlume(LaunchOrigin);
            }
        }
    }
}

void AWW3Entity::FireAtPoint(const FVector& TargetWorldPos, bool bDamageCoverProps)
{
    if (!GM) return;
    // Failsafe: one-way "boom" kamikaze munitions ALWAYS self-detonate on impact instead of firing projectiles!
    if (Def.Weapon.Type == TEXT("boom") || IsSuicideDrone())
    {
        const FVector ImpactLoc = TargetWorldPos + FVector(0.f, 0.f, 40.f);
        SetActorLocation(ImpactLoc);
        DetonateKamikaze(ImpactLoc, nullptr);
        return;
    }
    if (IsDroneCarrierUnit())
    {
        // Failsafe: Drone Carriers never fire hull bullets/missiles
        return;
    }
    // FPV Drone Team (fpvt): launch real mini flying FPV Kamikaze Drone entity (85 cm) toward target ground point on cooldown!
    if (Def.Key == TEXT("fpvt") && FPVLaunchCooldown <= 0.f)
    {
        FPVLaunchCooldown = 8.5f;
        const FVector LaunchPos = GetActorLocation() + GetActorForwardVector().GetSafeNormal2D() * 95.f + FVector(0.f, 0.f, 180.f);
        AWW3Entity* SpawnedFPV = GM->SpawnEntity(Team, TEXT("drone"), false, LaunchPos, true);
        if (!SpawnedFPV)
        {
            SpawnedFPV = GM->SpawnEntity(Team, TEXT("shahed"), false, LaunchPos, true);
        }
        if (SpawnedFPV)
        {
            SpawnedFPV->SetActorScale3D(FVector(0.45f));
            SpawnedFPV->OrderMove(TargetWorldPos, true);
            Cooldown = FMath::Max(2.2f, Def.Weapon.CooldownSec);
            if (FApp::CanEverRender())
            {
                GM->SpawnSmokePuff(LaunchPos, 65.f, 0.9f);
            }
            return;
        }
    }
    if (IsJetAircraft() && Def.Key != TEXT("ac130"))
    {
        JetBreakawayTimer = 3.2f;
    }
    UWorld* W = GetWorld();
    const bool bEmptyAmmoFallback = (Def.Category == EWW3Category::Infantry && IsOutOfAmmo());
    if (GM->MatchMode != EWW3MatchMode::TestRange && !GM->bGodInfAmmo && MaxAmmo > 0.f)
    {
        Ammo = FMath::Max(0.f, Ammo - 1.f);
    }

    const FWW3FactionDef* F = GM->GetFaction(FactionKey);
    const FWW3TeamState* TeamSt = GM->GetTeamConst(Team);
    float UpgDmg = TeamSt ? TeamSt->UpgradeDamageMult : 1.f;
    if (TeamSt)
    {
        UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.AllDamageMult);
        UpgDmg *= FMath::Max(0.5f, TeamSt->ActiveMods.MomentumDmgMult);
        if (Def.Category == EWW3Category::Infantry)      UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.InfantryDamageMult);
        else if (Def.Category == EWW3Category::Vehicle)  UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.VehicleDamageMult);
        else if (Def.Category == EWW3Category::Aircraft) UpgDmg *= FMath::Max(0.25f, TeamSt->ActiveMods.AirDamageMult);
        if (Def.Cls == TEXT("arty") || Def.Weapon.Type == TEXT("arty") || Def.Weapon.Type == TEXT("rocket"))
        {
            UpgDmg *= FMath::Max(0.5f, TeamSt->ActiveMods.ArtilleryDamageMult);
        }
        if (TeamSt->bTechTotalWar && Def.Category == EWW3Category::Infantry) UpgDmg *= 1.15f;
        if (TeamSt->ActivePosture == EWW3StrategicPosture::Blitz) UpgDmg *= 1.10f;
        if (!TeamSt->bCommanderLost && F) UpgDmg *= (1.f + F->Commander.DmgBonus);
    }
    const float VetDmg = WW3CombatRules::GetVetDamageMult(VetRank);
    const float FireRateK = FWW3CombatMechanics::GetSuppressionFireRateMultiplier(GetSuppressionState());
    Cooldown = FMath::Max(0.15f, Def.Weapon.CooldownSec) / FMath::Max(0.25f, FireRateK);
    if (CommissarAuraTimer > 0.f) Cooldown /= 1.20f;
    if (RaidLeadAuraTimer > 0.f)  Cooldown /= 1.15f;
    if (EWJammedTimer > 0.f)      Cooldown *= 1.33f;
    if (TeamSt)
    {
        Cooldown *= FMath::Clamp(TeamSt->ActiveMods.MomentumRofCooldownMult, 0.5f, 1.5f);
        if (Def.Category == EWW3Category::Vehicle)
        {
            Cooldown *= FMath::Clamp(TeamSt->ActiveMods.VehicleReloadMult, 0.5f, 1.5f);
        }
    }
    if (!IsBuilding() && Def.Category == EWW3Category::Vehicle && HasVehicleCrit(EWW3VehicleCritType::MainGunDestroyed))
    {
        Cooldown *= WW3CombatRules::TurretJammedCooldownMult;
    }
    if (bEmptyAmmoFallback)
    {
        const FString WL = Def.Weapon.Type.ToString().ToLower();
        const bool bGunOrSnipe = (WL == TEXT("gun") || WL == TEXT("snipe") || WL == TEXT("rifle") || WL == TEXT("sniper") || WL == TEXT("mg"));
        if (bGunOrSnipe)
        {
            UpgDmg *= WW3CombatRules::EmptyAmmoInfGunDmgMult;
            Cooldown *= WW3CombatRules::EmptyAmmoInfGunCooldownMult;
        }
        else
        {
            UpgDmg *= WW3CombatRules::EmptyAmmoInfOtherDmgMult;
        }
    }
    RecoilAlpha = 1.f;
    TurretRecoilAlpha = 1.f;

    if (Def.Category == EWW3Category::Vehicle)
    {
        const FVector ShotDir2D = (TargetWorldPos - GetActorLocation()).GetSafeNormal2D();
        const float FwdDot = FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ShotDir2D);
        const float RightDot = FVector::DotProduct(GetActorRightVector().GetSafeNormal2D(), ShotDir2D);
        Suspension.PitchVel += FwdDot * VehiclePhys.CannonRecoilPitch * 9.8f;
        Suspension.RollVel  += -RightDot * VehiclePhys.CannonRecoilPitch * 8.0f;
        Suspension.HeaveVel -= 32.f;
        const bool bHasHeavyMainGun =
            Def.Cls == TEXT("tank") || Def.Cls == TEXT("arty") || Def.Cls == TEXT("ifv") || Def.Cls == TEXT("mlrs")
            || Def.Key == TEXT("tank") || Def.Key == TEXT("mbt") || Def.Key == TEXT("ifv") || Def.Key == TEXT("arty")
            || Def.Weapon.Type == TEXT("tank") || Def.Weapon.Type == TEXT("cannon") || Def.Weapon.Type == TEXT("arty") || Def.Weapon.Type == TEXT("ap");
        if (bIsHeavySPGHowitzer)
        {
            Suspension.PitchVel += FwdDot * VehiclePhys.CannonRecoilPitch * 4.5f;
            Suspension.HeaveVel -= 22.f;
            FireRecoilDuration = 0.56f;
            FireRecoilKickDeg = 6.2f;
            FireRecoilTimer = 0.56f;
        }
        else if (bHasHeavyMainGun)
        {
            FireRecoilDuration = 0.42f;
            FireRecoilKickDeg = 4.8f;
            FireRecoilTimer = 0.42f;
        }
    }

    const float Dmg = Def.Weapon.Damage * (F ? F->DamageMod : 1.f) * UpgDmg * VetDmg * GM->CurrentWeather.Acc;
    ShotCounter += 1.f;

    const FVector AimDir2D = (TargetWorldPos - GetActorLocation()).GetSafeNormal2D();
    FVector FwdDir = AimDir2D.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : AimDir2D;
    FVector Muzzle = (Def.Category == EWW3Category::Vehicle)
        ? (GetActorLocation() + FwdDir * (VisualRadius * 0.85f) + FVector(0.f, 0.f, VisualHeight * 0.62f))
        : (GetActorLocation() + FwdDir * (VisualRadius * 0.80f) + FVector(0.f, 0.f, VisualHeight * 0.56f));
    int32 InfShooterIdx = INDEX_NONE;
    if (bInGarrison)
    {
        const float GarR = GarrisonedBuilding.IsValid() ? FWW3CombatMechanics::GetActorFootprintRadiusUU(GarrisonedBuilding.Get()) : VisualRadius;
        Muzzle = GetActorLocation() + FwdDir * (GarR * 0.55f) + FVector(0.f, 0.f, WW3CombatConst::GarrisonMuzzleHeightUU);
    }
    else if (bHasIndependentTurret && TurretPivot)
    {
        const FVector BarrelFwd = TurretPivot->GetForwardVector().GetSafeNormal2D();
        if (!BarrelFwd.IsNearlyZero()) FwdDir = BarrelFwd;
        Muzzle = TurretPivot->GetComponentLocation() + FwdDir * (VisualRadius * 0.92f) + FVector(0.f, 0.f, VisualHeight * 0.16f);
    }
    else if (Def.Category == EWW3Category::Infantry && SquadPivots.Num() > 0)
    {
        if (IsHeroUnit())
        {
            LeaderCommandGestureTimer = FMath::Max(LeaderCommandGestureTimer, 0.85f);
        }
        const int32 AliveN = FMath::Clamp(Def.IsSingleModelInfantry() ? 1 : GetAliveSquadMembers(), 1, SquadPivots.Num());
        const int32 ShooterIdx = FMath::FloorToInt(ShotCounter) % AliveN;
        if (SquadPivots.IsValidIndex(ShooterIdx) && SquadPivots[ShooterIdx])
        {
            InfShooterIdx = ShooterIdx;
            SoldierRecoilAlpha[ShooterIdx] = 1.f;
            if (InfantryVisualHandles.IsValidIndex(ShooterIdx) && InfantryVisualHandles[ShooterIdx] != INDEX_NONE && W)
            {
                if (UWW3InfantryVisualSubsystem* InfSys = W->GetSubsystem<UWW3InfantryVisualSubsystem>())
                {
                    InfSys->NotifySoldierFired(InfantryVisualHandles[ShooterIdx]);
                }
            }
            if (ShooterIdx >= 0 && ShooterIdx < 4)
            {
                InfantryMemberShotCount[ShooterIdx] += 1;
                if (InfantryMemberShotCount[ShooterIdx] >= 12)
                {
                    InfantryMemberShotCount[ShooterIdx] = 0;
                    if (UWW3AudioSubsystem* ReloadAud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
                    {
                        ReloadAud->PlayInfantryReload(GetActorLocation());
                    }
                }
            }
            Muzzle = SquadPivots[ShooterIdx]->GetComponentLocation() + FwdDir * 58.f + FVector(0.f, 0.f, 100.f);
        }
    }

    const float PtDist = FVector::Dist2D(Muzzle, TargetWorldPos);
    const bool bPtMoving = (!bInGarrison && (bHasMove || CurrentVel2D.SizeSquared() > 625.f));
    const float PtAccBase = FWW3CombatMechanics::ComputeAccuracyMultiplier(
        PtDist, RangeUU(), EWW3CoverLevel::None, GetSuppressionState(),
        bPtMoving, (Def.Category == EWW3Category::Vehicle && bHasIndependentTurret));
    const float PtAcc = FMath::Clamp(
        PtAccBase * ((SpottedAccuracyBuffTimer > 0.f) ? 1.15f : 1.0f) * ((EWJammedTimer > 0.f) ? 0.75f : 1.0f),
        0.15f, 1.50f);
    if (W && (Def.Cls == TEXT("arty") || Def.Cls == TEXT("mlrs") || Def.Weapon.Type == TEXT("arty") || Def.Weapon.Type == TEXT("rocket") || Def.Key == TEXT("mortar")))
    {
        RecordGlobalArtilleryShot(Team, GetActorLocation(), W->GetTimeSeconds());
    }
    const float PtScatter = FMath::Clamp(WW3CombatConst::BaseScatterUU / FMath::Max(0.22f, PtAcc), 30.f, 240.f);
    const float ScatterX = AWW3GameMode::SimRandRange(W, -PtScatter, PtScatter);
    const float ScatterY = AWW3GameMode::SimRandRange(W, -PtScatter, PtScatter);
    const FVector HitLoc = TargetWorldPos + FVector(ScatterX, ScatterY, 35.f);
    const bool bHeavy = (Def.Category != EWW3Category::Infantry) || (Def.Weapon.Splash > 15.f);
    const FName WepType = Def.Weapon.Type;
    const EWW3WeaponAudioClass WepAudClass = ResolveEntityWeaponAudioClass(Def, WepType, FactionKey);
    const float SplashSim = Def.Weapon.Splash;
    const int32 MyTeam = Team;
    TWeakObjectPtr<AWW3Entity> WeakSelf(this);
    TWeakObjectPtr<AWW3GameMode> WeakGM(GM);

    // 8-Rocket MLRS Ripple-Fire Salvo (Force-Fire Ground / Mass Target)!
    if (IsRocketMLRSUnit())
    {
        const float RocketDmg = Dmg * 0.28f;
        LaunchSingleMLRSRocket(TargetWorldPos, nullptr, RocketDmg, SplashSim, bDamageCoverProps, 0);
        PendingSalvoCount = 7;
        SalvoDelayTimer = 0.16f;
        SalvoTargetEntity.Reset();
        SalvoTargetLocation = TargetWorldPos;
        SalvoRocketDamage = RocketDmg;
        SalvoRocketSplash = SplashSim;
        bSalvoDamageCoverProps = bDamageCoverProps;
        return;
    }

    const bool bHeavyCannon = bIsHeavySPGHowitzer
        || ((Def.Category == EWW3Category::Vehicle || Def.Category == EWW3Category::Naval || IsBuilding())
            && (WepType == TEXT("tank") || WepType == TEXT("cannon") || WepType == TEXT("arty") || WepType == TEXT("ap") || WepType == TEXT("bb") || SplashSim >= 18.f));
    const float MuzzleBlastScale = bIsHeavySPGHowitzer
        ? FMath::Clamp(VisualRadius * 0.78f, 185.f, 320.f)
        : (bHeavyCannon ? FMath::Clamp(VisualRadius * 0.54f, 135.f, 250.f) : (bHeavy ? 92.f : 44.f));
    const FVector EffectiveMuzzle = bIsHeavySPGHowitzer
        ? (Muzzle + FVector(0.f, 0.f, VisualHeight * 0.18f))
        : Muzzle;
    if (Def.Category == EWW3Category::Infantry)
    {
        // Cycle 10 + Infantry v2: prefer exact weapon 'muzzle' socket from skeletal subsystem (fallback to pivot height)
        if (IsAlive() && FApp::CanEverRender() && GM->ActiveFXCount < 44)
        {
            const bool bIsATGMInf = (Def.Key == TEXT("at") || Def.Key == TEXT("atgm") || Def.Key == TEXT("rpg") || Def.Key == TEXT("javelin")
                || Def.Cls == TEXT("at") || WepType == TEXT("at") || WepType == TEXT("rocket") || WepType == TEXT("missile") || SplashSim > 15.f);
            FVector InfSparkPos = (InfShooterIdx != INDEX_NONE && SquadPivots.IsValidIndex(InfShooterIdx) && SquadPivots[InfShooterIdx])
                ? (SquadPivots[InfShooterIdx]->GetComponentLocation() + FVector(0.f, 0.f, 125.f) + FwdDir * 75.f)
                : (GetActorLocation() + FVector(0.f, 0.f, 125.f) + GetActorForwardVector() * 75.f);
            FVector InfSparkDir = FwdDir;
            if (InfShooterIdx != INDEX_NONE && InfantryVisualHandles.IsValidIndex(InfShooterIdx) && W)
            {
                if (UWW3InfantryVisualSubsystem* InfSys = W->GetSubsystem<UWW3InfantryVisualSubsystem>())
                {
                    FVector SockLoc, SockDir;
                    if (InfSys->GetSoldierMuzzleWorldLocation(InfantryVisualHandles[InfShooterIdx], SockLoc, SockDir))
                    {
                        InfSparkPos = SockLoc;
                        if (!SockDir.IsNearlyZero()) InfSparkDir = SockDir.GetSafeNormal();
                    }
                }
            }
            GM->SpawnMuzzleBlast(InfSparkPos, InfSparkDir, bIsATGMInf ? 0.75f : 0.35f, false);
        }
    }
    else
    {
        GM->SpawnMuzzleBlast(EffectiveMuzzle, FwdDir, MuzzleBlastScale, bHeavyCannon);
    }
    if (bIsHeavySPGHowitzer)
    {
        GM->SpawnImpactFX(EffectiveMuzzle + FwdDir * 28.f, FMath::Clamp(VisualRadius * 0.58f, 145.f, 240.f), FLinearColor(1.0f, 0.44f, 0.08f, 1.f), 0.34f);
        GM->TriggerCameraShake(GetActorLocation(), 0.56f);
    }
    if (bHeavy)
    {
        const FVector KickDustPos = GetActorLocation() + FwdDir * (VisualRadius * 0.6f) + FVector(0.f, 0.f, 16.f);
        UWW3VfxDirector* FirePtVfxDir = W ? W->GetSubsystem<UWW3VfxDirector>() : nullptr;
        if (FirePtVfxDir)
        {
            FirePtVfxDir->SpawnDustPuff(KickDustPos, bIsHeavySPGHowitzer ? 175.f : 118.f, bIsHeavySPGHowitzer ? 1.25f : 0.95f, GM->GetBiomeDustTint());
        }
        else if (UWW3VFXSubsystem* VfxSys = W ? W->GetSubsystem<UWW3VFXSubsystem>() : nullptr; VfxSys && VfxSys->GetLoadedSystemCount() > 0)
        {
            VfxSys->SpawnVehicleDust(KickDustPos, bIsHeavySPGHowitzer ? 1.25f : 0.82f);
        }
        else
        {
            GM->SpawnDustPuff(KickDustPos, bIsHeavySPGHowitzer ? 165.f : 110.f, bIsHeavySPGHowitzer ? 1.15f : 0.85f);
        }
        if (bHeavyCannon && Def.Category == EWW3Category::Vehicle && W && !(GM->bIsAuthoredMap && FirePtVfxDir))
        {
            const FVector BarrelGroundPos = GetActorLocation() + FwdDir * (VisualRadius * 0.95f) + FVector(0.f, 0.f, 10.f);
            const float BlastDustScale = bIsHeavySPGHowitzer
                ? FMath::Clamp(VisualRadius / 170.f, 1.15f, 1.95f)
                : FMath::Clamp(VisualRadius / 240.f, 0.72f, 1.35f);
            AWW3FXActor::SpawnDustPuff(W, BarrelGroundPos, GM->GetBiomeDustTint(), BlastDustScale, bIsHeavySPGHowitzer ? 0.92f : 0.65f);
        }
    }
    if (W) LastFireTime = W->GetTimeSeconds();
    if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->ReportCombatEvent(bHeavy ? 0.10f : 0.04f);
        Aud->PlayWeaponShot(WepAudClass, EffectiveMuzzle, this, bHeavy ? 1.0f : 0.85f);
    }

    GM->SpawnBallisticProjectile(EffectiveMuzzle, HitLoc, WepType, SplashSim >= 22.f,
        [WeakSelf, WeakGM, Dmg, WepType, WepAudClass, SplashSim, bHeavy, MyTeam, bDamageCoverProps](AWW3ProjectileActor*, const FVector& ImpactPos, const FVector& ImpactDir, bool)
        {
            AWW3GameMode* LocalGM = WeakGM.Get();
            if (!LocalGM) return;
            AWW3Entity* Att = WeakSelf.Get();
            const float EffectiveRadiusUU = FMath::Max(SplashSim * LocalGM->UUPerSimPx, 240.f);
            const float R2 = EffectiveRadiusUU * EffectiveRadiusUU;
            UWW3AudioSubsystem* LAud = LocalGM->GetWorld() ? LocalGM->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr;

            LocalGM->SpawnImpactFX(ImpactPos, bHeavy ? 190.f + SplashSim * 3.2f : 72.f, FLinearColor(1.f, 0.56f, 0.14f), bHeavy ? 0.90f : 0.36f);
            if (bHeavy && SplashSim >= 18.f)
            {
                LocalGM->SpawnImpactCrater(ImpactPos, FMath::Clamp(140.f + SplashSim * 2.5f, 155.f, 340.f));
                LocalGM->ApplyExplosionShockwaveToNearby(ImpactPos, FMath::Max(420.f, EffectiveRadiusUU * 1.4f), FMath::Clamp(Dmg * 0.25f, 8.f, 60.f));
                if (LAud)
                {
                    LAud->PlayExplosion(ResolveExplosionSize(SplashSim), ImpactPos, 0.90f);
                }
                if (UWorld* LW = LocalGM->GetWorld())
                {
                    if (UWW3AISubsystem* LAI = LW->GetSubsystem<UWW3AISubsystem>())
                    {
                        LAI->StampCombatHeat(ImpactPos, 1.2f);
                    }
                }
            }
            else if (LAud)
            {
                LAud->PlayImpact(WepAudClass, EWW3ImpactSurface::Dirt, ImpactPos, 0.72f);
            }

            // 1. Damage AWW3Entity targets in splash zone (plus Battle-mode 0.50x splash friendly fire on non-building units)
            TArray<AWW3Entity*> SplashVictims;
            LocalGM->QueryEntitiesInRadius(ImpactPos, EffectiveRadiusUU, SplashVictims);
            for (AWW3Entity* E : SplashVictims)
            {
                if (!IsValid(E) || !E->IsAlive()) continue;
                if (LocalGM->AreEnemies(MyTeam, E->Team))
                {
                    E->ApplyHit(Dmg * 0.75f, Att, WepType, ImpactDir);
                }
                else if (LocalGM->MatchMode == EWW3MatchMode::Battle && !E->IsBuilding() && E != Att)
                {
                    E->ApplyHit(Dmg * 0.75f * WW3CombatRules::SplashFriendlyFireMult, Att, WepType, ImpactDir);
                }
            }

            // 2. Cross-Universe splash onto Mass units
            if (UWorld* LW = LocalGM->GetWorld())
            {
                if (UWW3MassBattleSubsystem* MassSys = LW->GetSubsystem<UWW3MassBattleSubsystem>())
                {
                    MassSys->ApplyExternalDamageInRadius(ImpactPos, EffectiveRadiusUU, Dmg, MyTeam, MapWeaponToMassClass(WepType));
                }
            }

            // 3. Damage destructible cover props (especially on Force-Fire Ground)
            if ((bDamageCoverProps || SplashSim > 0.f) && LocalGM->CoverProps.Num() > 0)
            {
                TArray<AWW3CoverPropActor*, TInlineAllocator<16>> HitProps;
                for (AWW3CoverPropActor* Prop : LocalGM->CoverProps)
                {
                    if (IsValid(Prop) && FVector::DistSquared2D(Prop->GetActorLocation(), ImpactPos) < R2)
                    {
                        HitProps.Add(Prop);
                    }
                }
                for (AWW3CoverPropActor* Prop : HitProps)
                {
                    if (IsValid(Prop)) Prop->ApplyExplosiveDamage(Dmg * (bDamageCoverProps ? 0.65f : 0.40f));
                }
            }
        });
}

bool AWW3Entity::IsRocketMLRSUnit() const
{
    if (IsBuilding()) return false;
    const FString KeyCheckL = Def.Key.ToString().ToLower();
    if (Def.bDroneCarrier || KeyCheckL == TEXT("dcarrier") || KeyCheckL == TEXT("drone_carrier"))
    {
        return false;
    }
    const FString ClsL = Def.Cls.ToString().ToLower();
    const FString WepL = Def.Weapon.Type.ToString().ToLower();
    if (ClsL == TEXT("mlrs") || WepL == TEXT("mlrs"))
    {
        return true;
    }
    if (ClsL != TEXT("arty") && WepL != TEXT("rocket"))
    {
        return false;
    }
    if (WepL == TEXT("rocket"))
    {
        return true;
    }
    const FString KeyL = Def.Key.ToString().ToLower();
    const FString NameL = Def.Name.ToLower();
    return KeyL == TEXT("krb") || KeyL == TEXT("bmt")
        || KeyL.Contains(TEXT("mlrs")) || KeyL.Contains(TEXT("himars")) || KeyL.Contains(TEXT("grad"))
        || KeyL.Contains(TEXT("tornado")) || KeyL.Contains(TEXT("fajr")) || KeyL.Contains(TEXT("katyusha"))
        || KeyL.Contains(TEXT("tos")) || KeyL.Contains(TEXT("smersh")) || KeyL.Contains(TEXT("fateh"))
        || NameL.Contains(TEXT("mlrs")) || NameL.Contains(TEXT("himars")) || NameL.Contains(TEXT("grad"))
        || NameL.Contains(TEXT("tornado")) || NameL.Contains(TEXT("fajr")) || NameL.Contains(TEXT("katyusha"))
        || NameL.Contains(TEXT("tos")) || NameL.Contains(TEXT("smersh")) || NameL.Contains(TEXT("fateh"))
        || NameL.Contains(TEXT("rocket")) || NameL.Contains(TEXT("zolfaghar"));
}

void AWW3Entity::TickPendingSalvo(float Dt)
{
    if (PendingSalvoCount <= 0 || !IsAlive() || !GM)
    {
        PendingSalvoCount = 0;
        return;
    }
    SalvoDelayTimer -= Dt;
    if (SalvoDelayTimer > 0.f)
    {
        return;
    }

    const int32 RocketIndex = FMath::Clamp(8 - PendingSalvoCount, 1, 7);
    --PendingSalvoCount;
    SalvoDelayTimer = (PendingSalvoCount > 0) ? 0.16f : 0.f;

    AWW3Entity* LiveTarget = SalvoTargetEntity.Get();
    FVector TargetPos = SalvoTargetLocation;
    if (LiveTarget && LiveTarget->IsAlive())
    {
        TargetPos = LiveTarget->GetActorLocation();
        SalvoTargetLocation = TargetPos;
    }
    else
    {
        LiveTarget = nullptr;
    }

    LaunchSingleMLRSRocket(TargetPos, LiveTarget, SalvoRocketDamage, SalvoRocketSplash, bSalvoDamageCoverProps, RocketIndex);
}

void AWW3Entity::LaunchSingleMLRSRocket(const FVector& AimTargetPos, AWW3Entity* OptionalTarget, float RocketDmg, float SplashSim, bool bDamageCoverProps, int32 RocketIndex)
{
    if (!GM) return;
    UWorld* W = GetWorld();

    const FVector AimDir2D = (AimTargetPos - GetActorLocation()).GetSafeNormal2D();
    const FVector FwdDir = AimDir2D.IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : AimDir2D;
    const FVector RightDir(-FwdDir.Y, FwdDir.X, 0.f);

    // Staggered 2x4 pod-rail launch offset so all 8 ripple rockets visibly leave distinct tubes!
    const float ColOff = (static_cast<float>(RocketIndex % 4) - 1.5f) * 28.f;
    const float RowOff = static_cast<float>(RocketIndex / 4) * 18.f + 16.f;
    const FVector PodOffset = RightDir * ColOff + FVector(0.f, 0.f, RowOff);
    const FVector Muzzle = GetActorLocation() + FwdDir * (VisualRadius * 0.45f) + FVector(0.f, 0.f, VisualHeight * 0.78f) + PodOffset;

    FVector LeadOffset = FVector::ZeroVector;
    if (OptionalTarget && OptionalTarget->IsAlive())
    {
        const FVector2D TargetVel2D = OptionalTarget->GetVelocity2D();
        const float LeadSec = FMath::Clamp(static_cast<float>(FVector::Dist2D(Muzzle, AimTargetPos)) / 4800.f, 0.f, 0.55f);
        LeadOffset = FVector(TargetVel2D.X * LeadSec, TargetVel2D.Y * LeadSec, 0.f);
    }

    // Slight tactical salvo spread (±140 cm) across the impact zone
    const float SpreadX = AWW3GameMode::SimRandRange(W, -140.f, 140.f);
    const float SpreadY = AWW3GameMode::SimRandRange(W, -140.f, 140.f);
    const FVector HitLoc = AimTargetPos + LeadOffset + FVector(SpreadX, SpreadY, 35.f);

    RecoilAlpha = 0.85f;
    if (Def.Category == EWW3Category::Vehicle)
    {
        const float FwdDot = static_cast<float>(FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), FwdDir));
        Suspension.PitchVel += FwdDot * VehiclePhys.CannonRecoilPitch * 5.2f;
        Suspension.HeaveVel -= 18.f;
        FireRecoilDuration = 0.42f;
        FireRecoilKickDeg = 4.8f;
        FireRecoilTimer = 0.42f;
    }

    // Ignition flash at pod mouth + backblast exhaust dust behind launcher
    GM->SpawnMuzzleBlast(Muzzle, FwdDir, FMath::Clamp(VisualRadius * 0.44f, 120.f, 210.f), true);
    const FVector BackblastPos = GetActorLocation() - FwdDir * (VisualRadius * 0.65f) + FVector(0.f, 0.f, 20.f);
    if (UWW3VfxDirector* VfxDir = W ? W->GetSubsystem<UWW3VfxDirector>() : nullptr)
    {
        VfxDir->SpawnDustPuff(BackblastPos, 138.f, 1.05f, GM->GetBiomeDustTint());
    }
    else if (UWW3VFXSubsystem* VfxSys = W ? W->GetSubsystem<UWW3VFXSubsystem>() : nullptr; VfxSys && VfxSys->GetLoadedSystemCount() > 0)
    {
        VfxSys->SpawnVehicleDust(BackblastPos, 0.90f);
    }
    else
    {
        GM->SpawnDustPuff(BackblastPos, 128.f, 0.95f);
    }

    if (W) LastFireTime = W->GetTimeSeconds();
    if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->ReportCombatEvent(0.08f);
        Aud->PlayWeaponShot(EWW3WeaponAudioClass::RPG_ATGM_Launch, Muzzle, this, 1.0f);
    }

    const int32 MyTeam = Team;
    const FName RocketWepType = TEXT("rocket");
    TWeakObjectPtr<AWW3Entity> WeakSelf(this);
    TWeakObjectPtr<AWW3Entity> WeakTarget(OptionalTarget);
    TWeakObjectPtr<AWW3GameMode> WeakGM(GM);

    // Launch visible unguided corkscrew rocket ("rocket") with glowing mach-diamond exhaust plume & smoke contrails!
    GM->SpawnBallisticProjectile(Muzzle, HitLoc, RocketWepType, true,
        [WeakSelf, WeakTarget, WeakGM, RocketDmg, RocketWepType, SplashSim, MyTeam, bDamageCoverProps](AWW3ProjectileActor*, const FVector& ImpactPos, const FVector& ImpactDir, bool)
        {
            AWW3GameMode* LocalGM = WeakGM.Get();
            if (!LocalGM) return;
            AWW3Entity* Att = WeakSelf.Get();
            AWW3Entity* Vic = WeakTarget.Get();

            const float EffectiveSplash = FMath::Max(SplashSim, 26.f);
            const float EffectiveRadiusUU = FMath::Max(EffectiveSplash * LocalGM->UUPerSimPx, 280.f);
            const float R2 = EffectiveRadiusUU * EffectiveRadiusUU;

            if (Vic && Vic->IsAlive() && FVector::DistSquared2D(Vic->GetActorLocation(), ImpactPos) <= FMath::Square(FMath::Max(240.f, Vic->GetSelectRadius() + 140.f)))
            {
                Vic->ApplyHit(RocketDmg, Att, RocketWepType, ImpactDir);
            }

            LocalGM->SpawnImpactFX(ImpactPos, 185.f + EffectiveSplash * 2.8f, FLinearColor(1.f, 0.56f, 0.14f), 0.85f);
            LocalGM->SpawnImpactCrater(ImpactPos, FMath::Clamp(145.f + EffectiveSplash * 2.2f, 165.f, 320.f));
            LocalGM->ApplyExplosionShockwaveToNearby(ImpactPos, FMath::Max(420.f, EffectiveRadiusUU * 1.35f), FMath::Clamp(RocketDmg * 0.28f, 10.f, 55.f));

            if (UWorld* LW = LocalGM->GetWorld())
            {
                if (UWW3AudioSubsystem* LAud = LW->GetSubsystem<UWW3AudioSubsystem>())
                {
                    LAud->PlayExplosion(EffectiveSplash >= 40.f ? EWW3ExplosionSize::Large : EWW3ExplosionSize::Medium, ImpactPos, 0.92f);
                }
                if (UWW3AISubsystem* LAI = LW->GetSubsystem<UWW3AISubsystem>())
                {
                    LAI->StampCombatHeat(ImpactPos, 0.9f);
                }
                if (UWW3MassBattleSubsystem* MassSys = LW->GetSubsystem<UWW3MassBattleSubsystem>())
                {
                    MassSys->ApplyExternalDamageInRadius(ImpactPos, EffectiveRadiusUU, RocketDmg, MyTeam, MapWeaponToMassClass(RocketWepType));
                }
            }

            TArray<AWW3Entity*> SplashVictims;
            LocalGM->QueryEntitiesInRadius(ImpactPos, EffectiveRadiusUU, SplashVictims);
            for (AWW3Entity* E : SplashVictims)
            {
                if (!IsValid(E) || E == Vic || !E->IsAlive()) continue;
                const FVector SplashDir = (E->GetActorLocation() - ImpactPos).GetSafeNormal();
                if (LocalGM->AreEnemies(MyTeam, E->Team))
                {
                    E->ApplyHit(RocketDmg * 0.60f, Att, RocketWepType, SplashDir);
                }
                else if (LocalGM->MatchMode == EWW3MatchMode::Battle && !E->IsBuilding() && E != Att)
                {
                    E->ApplyHit(RocketDmg * 0.60f * WW3CombatRules::SplashFriendlyFireMult, Att, RocketWepType, SplashDir);
                }
            }

            if ((bDamageCoverProps || EffectiveSplash > 0.f) && LocalGM->CoverProps.Num() > 0)
            {
                TArray<AWW3CoverPropActor*, TInlineAllocator<16>> HitProps;
                for (AWW3CoverPropActor* Prop : LocalGM->CoverProps)
                {
                    if (IsValid(Prop) && FVector::DistSquared2D(Prop->GetActorLocation(), ImpactPos) < R2)
                    {
                        HitProps.Add(Prop);
                    }
                }
                for (AWW3CoverPropActor* Prop : HitProps)
                {
                    if (IsValid(Prop)) Prop->ApplyExplosiveDamage(RocketDmg * (bDamageCoverProps ? 0.65f : 0.40f));
                }
            }
        },
        nullptr, false);
}

void AWW3Entity::ApplyHit(float Damage, AWW3Entity* Attacker, FName WeaponType, const FVector& ImpactDir)
{
    ApplyHitInternal(Damage, Attacker, WeaponType, ImpactDir, false, NAME_None);
}

void AWW3Entity::ApplyHitInternal(float Damage, AWW3Entity* Attacker, FName WeaponType, const FVector& ImpactDir, bool bPreEvaluatedArmor, FName PreEvaluatedZone)
{
    ApplyHitWithResult(Damage, Attacker, WeaponType, ImpactDir, bPreEvaluatedArmor, PreEvaluatedZone, nullptr, nullptr);
}

bool AWW3Entity::ApplyHitWithResult(float Damage, AWW3Entity* Attacker, FName WeaponType, const FVector& ImpactDir, bool bPreEvaluatedArmor, FName PreEvaluatedZone, bool* OutDeflected, FVector* OutReflectDir)
{
    if (OutDeflected) *OutDeflected = false;
    if (OutReflectDir) *OutReflectDir = FVector::UpVector;
    if (!IsAlive() || Damage <= 0.f) return false;
    if (GM && GM->MatchMode == EWW3MatchMode::TestRange && GM->bGodInvincible && Team == 0) return false;

    // Mountain Fortress rule: immune to ALL weapons except Bunker Buster (2 hits destroy it!)
    if (Def.bMountainFortress)
    {
        if (WeaponType != TEXT("bb"))
        {
            if (GM && FMath::FRand() < 0.25f)
            {
                GM->PushFloatingCombatText(TEXT("IMMUNE (NEED BUNKER BUSTER)"), GetActorLocation() + FVector(0, 0, VisualHeight + 60.f), FLinearColor(0.98f, 0.78f, 0.28f, 1.f), 1.5f);
            }
            return false;
        }
        Health -= MaxHealth * 0.55f;
        if (Health <= 0.f) Die(Attacker);
        return true;
    }

    // Mobile Iron Dome active interception of incoming rockets/missiles/artillery!
    if (GM && Attacker && (WeaponType == TEXT("arty") || WeaponType == TEXT("rocket") || WeaponType == TEXT("missile") || WeaponType == TEXT("boom")))
    {
        if (GM->TryIronDomeIntercept(Attacker->Team, GetActorLocation(), WeaponType))
        {
            return false;
        }
    }

    UWorld* W = GetWorld();
    EWW3CoverLevel EffectiveCover = CurrentCover;
    if (Def.Category == EWW3Category::Infantry && W)
    {
        const FVector ThreatLoc = Attacker ? Attacker->GetActorLocation() : FVector::ZeroVector;
        EffectiveCover = FWW3CombatMechanics::EvaluateCoverAtWorld(W, this, GetActorLocation(), ThreatLoc, bInDugout, bInGarrison);
        CurrentCover = EffectiveCover;
        SyncCoverStateEnum();
    }

    const bool bMovingInOpen = (Def.Category == EWW3Category::Infantry && EffectiveCover == EWW3CoverLevel::None && (bIsCurrentlyMoving || CurrentVel2D.SizeSquared() > 625.f));
    float FinalDamage = Damage;
    if (W && !IsBuilding() && (W->GetTimeSeconds() - LastMoveTimeSec) <= WW3CombatRules::MovingTargetWindowSec
        && WW3CombatRules::IsWeaponSubjectToMovingTargetPenalty(WeaponType))
    {
        FinalDamage *= WW3CombatRules::MovingTargetDmgMult;
    }
    if (Def.Category == EWW3Category::Infantry)
    {
        FinalDamage *= FWW3CombatMechanics::GetCoverDamageMultiplier(EffectiveCover, WeaponType, bMovingInOpen);
    }

    // Canonical Directional Armor (0.80/1.20/1.60 + hull-down + small-arms bounce) & criticals
    if (!IsBuilding() && Def.Category == EWW3Category::Vehicle)
    {
        FName HitZone = PreEvaluatedZone;
        if (!bPreEvaluatedArmor)
        {
            FVector EffIncoming = ImpactDir;
            if (EffIncoming.IsNearlyZero() && Attacker)
            {
                EffIncoming = (GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal();
            }
            if (!EffIncoming.IsNearlyZero())
            {
                const FName AttKey = Attacker ? Attacker->Def.Key : NAME_None;
                const FName AttCls = Attacker ? Attacker->Def.Cls : NAME_None;
                const bool bHullDown = (bInDugout || CurrentCover >= EWW3CoverLevel::Heavy);
                const FWW3VehicleHitEval HitEval = FWW3CombatMechanics::EvaluateVehicleHit(
                    W, EffIncoming, GetActorForwardVector(), GetActorRightVector(),
                    WeaponType, AttKey, AttCls, Def.Armor, Def.Cls,
                    GetHealthRatio(), VehicleCritsMask, Damage, bHullDown);

                FinalDamage *= HitEval.DamageMult;
                HitZone = HitEval.HitZone;
                if (OutDeflected) *OutDeflected = HitEval.bDeflected;
                if (OutReflectDir) *OutReflectDir = HitEval.ReflectDir;

                if (HitEval.bDeflected)
                {
                    if (DeflectedTextCooldown <= 0.f)
                    {
                        DeflectedTextCooldown = WW3CombatConst::DeflectedTextCooldownSec;
                        FWW3CombatMechanics::PushCombatWorldText(
                            W,
                            GetActorLocation() + FVector(0.f, 0.f, VisualHeight + 54.f),
                            TEXT("Deflected"),
                            FLinearColor(0.68f, 0.70f, 0.74f, 1.f),
                            1.4f);
                    }
                }
                else if (HitEval.InflictedCrit != EWW3VehicleCritType::None)
                {
                    VehicleCritsMask |= WW3CombatConst::CritBit(HitEval.InflictedCrit);
                    if (HitEval.InflictedCrit == EWW3VehicleCritType::DriverKilled)
                    {
                        DriverStunTimer = FMath::Max(DriverStunTimer, WW3CombatConst::DriverKilledStunSec);
                    }
                    FWW3CombatMechanics::PushCombatWorldText(
                        W,
                        GetActorLocation() + FVector(0.f, 0.f, VisualHeight + 76.f),
                        FWW3CombatMechanics::GetVehicleCritLabel(HitEval.InflictedCrit),
                        FLinearColor(1.0f, 0.22f, 0.16f, 1.f),
                        2.3f);
                }
            }
        }

        if (HitZone == TEXT("REAR") && (!OutDeflected || !(*OutDeflected)))
        {
            if (GM && AWW3GameMode::SimRand01(W) < 0.35f)
            {
                GM->PushFloatingCombatText(TEXT("REAR +60%!"), GetActorLocation() + FVector(0, 0, VisualHeight + 65.f), FLinearColor(1.f, 0.28f, 0.16f, 1.f), 1.4f);
            }
        }
        else if (HitZone == TEXT("FLANK") && (!OutDeflected || !(*OutDeflected)))
        {
            if (GM && AWW3GameMode::SimRand01(W) < 0.28f)
            {
                GM->PushFloatingCombatText(TEXT("FLANK +20%"), GetActorLocation() + FVector(0, 0, VisualHeight + 55.f), FLinearColor(0.98f, 0.72f, 0.20f, 1.f), 1.3f);
            }
        }
        else if (HitZone == TEXT("FRONT"))
        {
            if (Stance == EWW3TacticalStance::Armored) FinalDamage *= 0.86f;
            if (VehicleKit == EWW3VehicleKit::DozerBlade) FinalDamage *= 0.85f;
            if (VehicleKit == EWW3VehicleKit::HeavyMineRoller && (WeaponType == TEXT("boom") || WeaponType == TEXT("arty") || WeaponType == TEXT("rocket")))
            {
                FinalDamage *= 0.80f;
            }
        }

        if (VehicleKit == EWW3VehicleKit::SlatCage && (WeaponType == TEXT("at") || WeaponType == TEXT("rocket") || WeaponType == TEXT("boom") || WeaponType == TEXT("missile")))
        {
            FinalDamage *= 0.75f;
        }

        // Cycle 8 CoH3 / MW Active Protection System (APS): intercept 30% of heavy damage on Super-Tanks & MBTs with airborne golden-white countermeasure burst!
        if (bHasApsSystem && FinalDamage >= 35.f && ApsCooldownTimer <= 0.f)
        {
            FinalDamage *= 0.70f;
            ApsCooldownTimer = 7.5f;
            if (GM && FApp::CanEverRender() && GM->ActiveFXCount < 42)
            {
                FVector InterceptDir = FVector::ZeroVector;
                if (!ImpactDir.IsNearlyZero())
                {
                    InterceptDir = (-ImpactDir).GetSafeNormal2D();
                }
                else if (Attacker)
                {
                    InterceptDir = (Attacker->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
                }
                if (InterceptDir.IsNearlyZero())
                {
                    InterceptDir = GetActorForwardVector().GetSafeNormal2D();
                }
                const FVector ApsPos = GetActorLocation()
                    + InterceptDir * FMath::Clamp(VisualRadius * 0.65f, 110.f, 220.f)
                    + FVector(0.f, 0.f, VisualHeight * 0.78f);
                GM->SpawnMuzzleBlast(ApsPos, InterceptDir, 68.f, false);
                GM->SpawnImpactFX(ApsPos, 130.f, FLinearColor(1.0f, 0.95f, 0.68f, 1.0f), 0.35f);
            }
        }

        // Direct hit physical chassis rock along impact direction (makes heavy hits visibly rock tank suspension!)
        FVector HitRockDir = ImpactDir;
        if (HitRockDir.IsNearlyZero() && Attacker)
        {
            HitRockDir = (GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D();
        }
        if (!HitRockDir.IsNearlyZero() && FinalDamage >= 12.f)
        {
            const float MassK = 35.f / FMath::Max(4.f, VehiclePhys.MassTons);
            const float HitScale = FMath::Clamp((FinalDamage / 65.f) * MassK, 0.35f, 3.2f);
            const float FwdDot = FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), HitRockDir.GetSafeNormal2D());
            const float RightDot = FVector::DotProduct(GetActorRightVector().GetSafeNormal2D(), HitRockDir.GetSafeNormal2D());
            Suspension.PitchVel += FwdDot * 18.f * HitScale;
            Suspension.RollVel  += -RightDot * 22.f * HitScale;
            Suspension.HeaveVel -= FMath::Clamp(12.f * HitScale, 4.f, 28.f);
        }
    }

    // Player Retreat (0.70x) vs Morale Rout (1.25x), Smoke cover, T3 Total War body armor, Bloc defensive upgrades & EW Revetment
    if (bPlayerRetreating)
    {
        FinalDamage *= WW3CombatRules::PlayerRetreatDmgInMult;
    }
    else if (IsRouting())
    {
        FinalDamage *= WW3CombatRules::MoraleRoutDmgInMult;
    }
    if (GM)
    {
        const FWW3TeamState* MyT = GM->GetTeamConst(Team);
        if (!IsBuilding() && GM->IsLocationInSmoke(GetActorLocation()))
        {
            FinalDamage *= 0.55f * (MyT ? FMath::Clamp(MyT->ActiveMods.SmokeDamageTakenMult, 0.5f, 1.f) : 1.f);
        }
        if (MyT)
        {
            if (MyT->ActivePosture == EWW3StrategicPosture::HoldTheLine) FinalDamage *= 0.82f;
            if (Def.Category == EWW3Category::Infantry && MyT->ActiveMods.InfantryTotalWarDmgInMult < 0.999f)
            {
                FinalDamage *= MyT->ActiveMods.InfantryTotalWarDmgInMult;
            }
            if (Def.Category == EWW3Category::Vehicle && (Def.Cls == TEXT("tank") || Def.Cls == TEXT("apc") || Def.Cls == TEXT("ifv")))
            {
                FinalDamage *= FMath::Clamp(MyT->ActiveMods.TankDamageTakenMult, 0.4f, 1.f);
            }
            if (WeaponType == TEXT("missile") || WeaponType == TEXT("rocket"))
            {
                FinalDamage *= FMath::Clamp(MyT->ActiveMods.MissileDamageTakenMult, 0.4f, 1.f);
            }
            if (IsBuilding() && (WeaponType == TEXT("arty") || WeaponType == TEXT("boom") || WeaponType == TEXT("bomb") || WeaponType == TEXT("rocket") || WeaponType == TEXT("missile")))
            {
                FinalDamage *= FMath::Clamp(MyT->ActiveMods.BlastBuildingDamageTakenMult, 0.4f, 1.f);
            }
        }
        if (GM->IsNearFriendlyRevetment(Team, EWW3RevetmentKind::ElectronicWarfare, GetActorLocation()) &&
            (WeaponType == TEXT("missile") || WeaponType == TEXT("boom") || WeaponType == TEXT("arty")))
        {
            FinalDamage *= 0.70f;
        }
    }

    // Submerged deep-stealth submarine immunity against ground tank/infantry weapons unless revealed by sonar/ASW!
    if (IsSubmarineUnit() && SubCurrentDepthZ < -105.f && StealthRevealTimer <= 0.f)
    {
        const bool bIsASWOrAirOrNaval = Attacker && (Attacker->Def.Category == EWW3Category::Naval || Attacker->Def.Category == EWW3Category::Aircraft);
        if (!bIsASWOrAirOrNaval && WeaponType != TEXT("torp") && WeaponType != TEXT("missile") && WeaponType != TEXT("bomb"))
        {
            return false;
        }
    }

    // Track flanker/attacker direction for smart hull armor facing & target urgency!
    if (Attacker && IsValid(Attacker))
    {
        LastAttackerEntity = Attacker;
        LastDamageSourceDir = (GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D();
        LastDamageSourceTimer = 4.0f;
    }
    else if (!ImpactDir.IsNearlyZero())
    {
        LastDamageSourceDir = ImpactDir.GetSafeNormal2D();
        LastDamageSourceTimer = 4.0f;
    }

    const int32 AliveBefore = (Def.Category == EWW3Category::Infantry && !Def.IsSingleModelInfantry()) ? GetAliveSquadMembers() : 1;
    Health -= FinalDamage;
    if (W) LastHitTime = W->GetTimeSeconds();

    // Notify player when their base or forces come under attack!
    if (Team == 0 && GM)
    {
        GM->NotifyPlayerUnderAttack(this);
    }

    if (!IsBuilding())
    {
        const FWW3FactionDef* F = GM ? GM->GetFaction(FactionKey) : nullptr;
        const float Frac = FinalDamage / FMath::Max(1.f, MaxHealth);
        const bool bInf = (Def.Category == EWW3Category::Infantry);
        const bool bWasPinned = IsPinned();
        const float CoverSupK = bInf ? UWW3CombatSubsystem::GetCoverSuppressionMultiplier(EffectiveCover) : 0.25f;
        const FWW3TeamState* DefTeamSt = GM ? GM->GetTeamConst(Team) : nullptr;
        const float RawSupRes = DefTeamSt ? DefTeamSt->ActiveMods.SuppressionResistMult : 1.f;
        const float SupResMult = (RawSupRes > 1.f) ? (1.f / RawSupRes) : FMath::Clamp(RawSupRes, 0.25f, 1.f);
        const FName AttKey = Attacker ? Attacker->Def.Key : NAME_None;
        const FName AttCls = Attacker ? Attacker->Def.Cls : NAME_None;
        const float SupImp = FWW3CombatMechanics::GetWeaponSuppressionImpulse(WeaponType, AttKey, AttCls, FinalDamage);
        Suppression = FMath::Min(1.f, Suppression + (SupImp + Frac * (bInf ? 1.1f : 0.35f)) * CoverSupK * SupResMult);

        if (bInf && !bWasPinned && IsPinned() && Team == 0)
        {
            // AWW3HUD auto-emits "Pinned!" world text from E->IsPinned() so only trigger the voice bark here.
            if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
            {
                Aud->PlayBarkByName(FactionKey, TEXT("pinned"), GetActorLocation(), static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 1.0f);
            }
        }
        if (bInf && Health > 0.f)
        {
            const int32 AliveAfter = Def.IsSingleModelInfantry() ? 1 : GetAliveSquadMembers();
            FVector HitDir = ImpactDir;
            if (HitDir.IsNearlyZero() && Attacker && IsValid(Attacker))
            {
                HitDir = (GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal();
            }
            // Kill the actual living squad member CLOSEST to the blast/attacker hit instead of always #3 -> #2 -> #1!
            if (!Def.IsSingleModelInfantry() && AliveAfter < AliveBefore)
            {
                if (Team == 0)
                {
                    if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
                    {
                        Aud->PlayBarkByName(FactionKey, TEXT("manDown"), GetActorLocation(), static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.95f);
                    }
                }
                const int32 NumToKill = FMath::Clamp(AliveBefore - AliveAfter, 1, 4);
                const FVector ThreatOrigin = (Attacker && IsValid(Attacker))
                    ? Attacker->GetActorLocation()
                    : (GetActorLocation() - HitDir * 300.f);
                UWW3InfantryVisualSubsystem* InfSys = W ? W->GetSubsystem<UWW3InfantryVisualSubsystem>() : nullptr;
                for (int32 k = 0; k < NumToKill; ++k)
                {
                    int32 ClosestIdx = INDEX_NONE;
                    float BestD2 = TNumericLimits<float>::Max();
                    for (int32 m = 0; m < FMath::Min(SquadPivots.Num(), 4); ++m)
                    {
                        if (bMemberDead[m] || !SquadPivots[m]) continue;
                        const float D2 = static_cast<float>(FVector::DistSquared2D(SquadPivots[m]->GetComponentLocation(), ThreatOrigin));
                        if (D2 < BestD2)
                        {
                            BestD2 = D2;
                            ClosestIdx = m;
                        }
                    }
                    if (ClosestIdx != INDEX_NONE)
                    {
                        bMemberDead[ClosestIdx] = true;
                        LastMemberHitDir[ClosestIdx] = HitDir;
                        if (InfSys && InfantryVisualHandles.IsValidIndex(ClosestIdx) && InfantryVisualHandles[ClosestIdx] != INDEX_NONE)
                        {
                            InfSys->TriggerDeath(InfantryVisualHandles[ClosestIdx], ClosestIdx, HitDir);
                        }
                    }
                }
            }
            // Trigger visible directional upper-body hit-react flinch on a random LIVING skeletal squadmate!
            if (W && InfantryVisualHandles.Num() > 0 && AliveAfter > 0)
            {
                TArray<int32, TInlineAllocator<4>> LiveSlots;
                for (int32 m = 0; m < FMath::Min(InfantryVisualHandles.Num(), 4); ++m)
                {
                    if (!bMemberDead[m] && InfantryVisualHandles[m] != INDEX_NONE)
                    {
                        LiveSlots.Add(m);
                    }
                }
                if (LiveSlots.Num() > 0)
                {
                    const int32 HitIdx = LiveSlots[AWW3GameMode::SimRandInt(W, 0, LiveSlots.Num() - 1)];
                    if (UWW3InfantryVisualSubsystem* InfSys = W->GetSubsystem<UWW3InfantryVisualSubsystem>())
                    {
                        InfSys->NotifySoldierHit(InfantryVisualHandles[HitIdx], HitDir);
                    }
                }
            }
        }

        const float Courage = F ? FMath::Max(0.3f, F->Morale.Courage) : 1.f;
        Morale = FMath::Max(0.f, Morale - Frac * 40.f / Courage);
        if (Attacker && !AttackTarget.IsValid() && IsCombatUnit() && !bHasMove) AttackTarget = Attacker;
    }

    if (Health <= 0.f)
    {
        Die(Attacker);
    }
    else if (!bAbandoned && AbandonGraceTimer <= 0.f && !IsBuilding()
        && Def.Category == EWW3Category::Vehicle && Def.Armor == TEXT("heavy")
        && (!GM || GM->MatchMode != EWW3MatchMode::TestRange))
    {
        const FWW3FactionDef* BailFac = GM ? GM->GetFaction(FactionKey) : nullptr;
        const EWW3MoraleDoctrine BailDoc = BailFac ? UWW3MoraleSubsystem::ResolveDoctrine(BailFac->Morale.Key) : EWW3MoraleDoctrine::Professional;
        if (BailDoc != EWW3MoraleDoctrine::Zealous && GetHealthRatio() < WW3CombatRules::CrewBailHPFrac)
        {
            TriggerCrewBailOut();
        }
    }
    return true;
}

void AWW3Entity::AddMoraleShock(float Amount)
{
    if (IsBuilding()) return;
    const FWW3FactionDef* F = GM ? GM->GetFaction(FactionKey) : nullptr;
    if (F && UWW3MoraleSubsystem::ResolveDoctrine(F->Morale.Key) == EWW3MoraleDoctrine::Zealous)
    {
        Morale = FMath::Min(100.f, Morale + Amount * 0.35f);
        return;
    }
    Morale = FMath::Max(0.f, Morale - Amount * (F ? F->Morale.Loss : 1.f));
}

void AWW3Entity::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    StopDroneBuzzAudio();
    StopTurretTraverseAudio();
    StopJetEngineAudio();
    DetachEngineAudioLoop();
    if (DustTrailVfxHandle > 0)
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->StopEmitter(DustTrailVfxHandle);
            }
        }
        DustTrailVfxHandle = 0;
    }
    if (bInGarrison && GM && GarrisonedBuilding.IsValid())
    {
        GM->UnregisterGarrisonOccupant(GarrisonedBuilding.Get(), this);
        GarrisonedBuilding.Reset();
        bInGarrison = false;
    }
    if (InfantryVisualHandles.Num() > 0 && GetWorld())
    {
        if (UWW3InfantryVisualSubsystem* InfSys = GetWorld()->GetSubsystem<UWW3InfantryVisualSubsystem>())
        {
            for (int32 H : InfantryVisualHandles)
            {
                if (H != INDEX_NONE) InfSys->ReleaseSoldier(H);
            }
        }
        InfantryVisualHandles.Reset();
    }
    if (bRegisteredNavObstacle && GetWorld())
    {
        if (UWW3PathfindingSubsystem* PathSys = GetWorld()->GetSubsystem<UWW3PathfindingSubsystem>())
        {
            PathSys->SetBuildingObstacleOBB(RegisteredObstacleCenter, RegisteredObstacleExtents, RegisteredObstacleYaw, false);
        }
        bRegisteredNavObstacle = false;
    }
    Super::EndPlay(EndPlayReason);
}

void AWW3Entity::Die(AWW3Entity* Killer)
{
    if (bDead) return;
    bDead = true;
    Health = 0.f;
    ClearWaypointQueue();
    MoveOrderGroupId = 0;
    bReverseGearActive = false;
    bForceFireGround = false;
    bForceFireEntity = false;
    ForceFireTarget.Reset();
    bGuardOrder = false;
    GuardFollowTarget.Reset();
    bEngagingMassTarget = false;
    RepairBuildingTarget.Reset();
    PendingGarrisonTarget.Reset();
    bHasCoverSnapSlots = false;
    bHasPendingCoverSprint = false;
    StopDroneBuzzAudio();
    StopTurretTraverseAudio();
    StopJetEngineAudio();
    DetachEngineAudioLoop();
    if (SiloWarningLight)
    {
        SiloWarningLight->SetIntensity(0.f);
    }
    if (DustTrailVfxHandle > 0)
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->StopEmitter(DustTrailVfxHandle);
            }
        }
        DustTrailVfxHandle = 0;
    }
    if (bInGarrison && GM && GarrisonedBuilding.IsValid())
    {
        GM->UnregisterGarrisonOccupant(GarrisonedBuilding.Get(), this);
        GarrisonedBuilding.Reset();
        bInGarrison = false;
    }
    SetSelected(false);

    if (UniqueEntityId != 0)
    {
        if (UWorld* WRouter = GetWorld())
        {
            if (UWW3CommandRouterSubsystem* Router = WRouter->GetSubsystem<UWW3CommandRouterSubsystem>())
            {
                Router->PruneDeadHandle(UniqueEntityId);
            }
        }
    }

    if (Killer && Killer->IsAlive())
    {
        Killer->AwardKill(static_cast<float>(Def.CostFunds));
    }

    if (UWorld* W = GetWorld())
    {
        if (UWW3MoraleSubsystem* Mor = W->GetSubsystem<UWW3MoraleSubsystem>())
        {
            Mor->RecordFriendlyCasualty(Team, GetActorLocation());
        }
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            if (Def.Category != EWW3Category::Infantry)
            {
                const EWW3ExplosionSize ExpSize = (IsBuilding() || Def.HP >= 800.f) ? EWW3ExplosionSize::Large
                    : ((Def.HP >= 350.f) ? EWW3ExplosionSize::Medium : EWW3ExplosionSize::Small);
                Aud->PlayExplosion(ExpSize, GetActorLocation(), 1.0f);
            }
            if (Team == 0)
            {
                Aud->PlayBarkByName(FactionKey, Def.Category == EWW3Category::Infantry ? TEXT("manDown") : TEXT("lost"),
                    GetActorLocation(), static_cast<int32>(GetUniqueID() & 0x7FFFFFFFu), 0.95f);
            }
        }
    }

    if (GM)
    {
        if (Def.Category != EWW3Category::Infantry)
        {
            GM->SpawnImpactFX(GetActorLocation() + FVector(0, 0, VisualHeight * 0.42f), VisualRadius * 2.8f, FLinearColor(1.f, 0.38f, 0.06f), 1.55f);
            UWW3VfxDirector* DieVfxDir = GetWorld() ? GetWorld()->GetSubsystem<UWW3VfxDirector>() : nullptr;
            if (!(GM->bIsAuthoredMap && DieVfxDir))
            {
                GM->SpawnScorchMark(FVector(GetActorLocation().X, GetActorLocation().Y, GetActorLocation().Z + 5.2f), VisualRadius * 2.4f);
            }
            GM->TriggerCameraShake(GetActorLocation(), IsBuilding() ? 1.0f : 0.55f);
            GM->ApplyExplosionShockwaveToNearby(GetActorLocation(), VisualRadius * 3.8f, IsBuilding() ? 48.f : 22.f);
            // Spawn real Chaos rigid-body charred hulk + flying explosive armor/debris chunks!
            if (bResolvedCohVehicle)
            {
                UpdateCohVehicleScorch(1.0f);
            }
            if (Body && Body->GetStaticMesh() && !IsHeliAircraft())
            {
                GM->SpawnPhysicsWreckAndDebris(Body->GetStaticMesh(), GetActorLocation(), GetActorRotation(), Body->GetComponentScale(), VisualRadius, IsBuilding());
            }
            // Cycle 2: Catastrophic tank/IFV/artillery ammo-rack cook-off vertical fire jet + 6.5s black oil plume + ballistic turret pop-off spin!
            if (Def.Category == EWW3Category::Vehicle && (Def.Cls == TEXT("tank") || Def.Cls == TEXT("arty") || Def.Cls == TEXT("ifv")))
            {
                GM->SpawnTankCookOffFX(GetActorLocation() + FVector(0.f, 0.f, VisualHeight * 0.45f), VisualRadius);
                if (bHasIndependentTurret && TurretMesh && TurretMesh->GetStaticMesh())
                {
                    GM->SpawnPoppedTurretDebris(TurretMesh->GetStaticMesh(), TurretMesh->GetComponentLocation(), TurretMesh->GetComponentRotation(), TurretMesh->GetComponentScale());
                }
                else
                {
                    GM->SpawnPoppedTurretDebris(nullptr, GetActorLocation() + FVector(0.f, 0.f, VisualHeight * 0.65f), GetActorRotation(), FVector(1.35f, 1.15f, 0.65f));
                }
            }
        }
        else
        {
            // Subtle ground dust puff for fallen infantry squad (NO vehicle fireball!)
            const FVector FallPos = GetActorLocation() + FVector(0.f, 0.f, 20.f);
            if (UWW3VfxDirector* VfxDir = GetWorld() ? GetWorld()->GetSubsystem<UWW3VfxDirector>() : nullptr)
            {
                VfxDir->SpawnDustPuff(FallPos, VisualRadius * 0.95f, 1.2f, GM->GetBiomeDustTint());
            }
            else if (UWW3VFXSubsystem* VfxSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3VFXSubsystem>() : nullptr; VfxSys && VfxSys->GetLoadedSystemCount() > 0)
            {
                VfxSys->SpawnVehicleDust(FallPos, 0.55f);
            }
            else
            {
                GM->SpawnDustPuff(FallPos, VisualRadius * 0.9f, 1.1f);
            }
        }
        if (bRegisteredNavObstacle && GetWorld())
        {
            if (UWW3PathfindingSubsystem* PathSys = GetWorld()->GetSubsystem<UWW3PathfindingSubsystem>())
            {
                PathSys->SetBuildingObstacleOBB(RegisteredObstacleCenter, RegisteredObstacleExtents, RegisteredObstacleYaw, false);
            }
            bRegisteredNavObstacle = false;
        }
        GM->OnEntityDied(this, Killer);
    }
    if (bRegisteredNavObstacle && GetWorld())
    {
        if (UWW3PathfindingSubsystem* PathSys = GetWorld()->GetSubsystem<UWW3PathfindingSubsystem>())
        {
            PathSys->SetBuildingObstacleOBB(RegisteredObstacleCenter, RegisteredObstacleExtents, RegisteredObstacleYaw, false);
        }
        bRegisteredNavObstacle = false;
    }

    SetActorEnableCollision(false);
    if (SelectRing)     SelectRing->SetVisibility(false);
    if (CoverRing)      CoverRing->SetVisibility(false);
    if (LeaderAuraRing) LeaderAuraRing->SetVisibility(false);

    if (Def.Category == EWW3Category::Infantry && SquadPivots.Num() > 0)
    {
        // Leave fallen soldiers visibly collapsing & lingering on the dirt for 3.5s instead of instant pop-out!
        bSquadDeathCollapsing = true;
        DeathCollapseTimer = 0.f;
        SetLifeSpan(3.5f);
    }
    else if (IsHeliAircraft())
    {
        // Fiery spin-crash descent down to ground impact + explosion + debris instead of vanishing instantly!
        bHeliCrashing = true;
        HeliCrashTimer = 0.f;
        HeliCrashSmokeAccum = 0.f;
        HeliCrashVel = FVector(static_cast<float>(CurrentVel2D.X) * 0.75f, static_cast<float>(CurrentVel2D.Y) * 0.75f, -120.f);
        SetLifeSpan(3.8f);
    }
    else
    {
        SetActorHiddenInGame(true);
        SetLifeSpan(0.1f);
    }
}
