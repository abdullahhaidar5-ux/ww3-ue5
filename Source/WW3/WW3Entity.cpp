#include "WW3Entity.h"
#include "WW3.h"
#include "WW3GameMode.h"
#include "WW3CombatSubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3MoraleSubsystem.h"
#include "WW3AudioSubsystem.h"
#include "WW3AISubsystem.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3ProjectileActor.h"
#include "WW3CoverPropActor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimSequence.h"
#include "Engine/World.h"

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

    SelectRing = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SelectRing"));
    SelectRing->SetupAttachment(Root);
    SelectRing->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SelectRing->SetGenerateOverlapEvents(false);
    SelectRing->CastShadow = false;
    SelectRing->SetCanEverAffectNavigation(false);

    CoverRing = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CoverRing"));
    CoverRing->SetupAttachment(Root);
    CoverRing->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CoverRing->SetGenerateOverlapEvents(false);
    CoverRing->CastShadow = false;
    CoverRing->SetCanEverAffectNavigation(false);

    Tags.Add(TEXT("WW3_Entity"));
}

void AWW3Entity::InitEntity(AWW3GameMode* InGM, int32 InTeam, const FWW3FactionDef& Faction, const FWW3EntityDef& InDef, bool bStartConstructed)
{
    GM = InGM;
    Team = InTeam;
    FactionKey = Faction.Key;
    Def = InDef;

    const FWW3TeamState* TeamSt = GM ? GM->GetTeamConst(Team) : nullptr;
    const float UpgHP = TeamSt ? TeamSt->UpgradeHPMult : 1.f;
    MaxHealth = FMath::Max(1.f, Def.HP * Faction.HPMod * UpgHP);
    Health = MaxHealth;
    Morale = 100.f;
    Suppression = 0.f;
    KillCount = 0;
    VetRank = 0;
    LastAliveMembers = Def.bLeader ? 1 : 4;

    if (Def.Category == EWW3Category::Infantry)      MaxAmmo = 18.f;
    else if (Def.Category == EWW3Category::Vehicle)  MaxAmmo = 14.f;
    else if (Def.Category == EWW3Category::Aircraft) MaxAmmo = 10.f;
    else                                             MaxAmmo = 0.f;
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

    BaseZ = GetActorLocation().Z;
    Suspension.GroundZ = BaseZ;
    LastYawDeg = GetActorRotation().Yaw;
    StuckCheckPos = GetActorLocation();

    if (Def.Category == EWW3Category::Aircraft)
    {
        // High clean tactical altitude matching ww3rts.dev (jets high, helis crisp above bridges!)
        const bool bIsJet = (Def.Cls == TEXT("jet") || Def.Key == TEXT("jet") || Def.MeshKey.Contains(TEXT("f15")) || Def.MeshKey.Contains(TEXT("f16")) || Def.MeshKey.Contains(TEXT("f18")) || Def.MeshKey.Contains(TEXT("su35")) || Def.MeshKey.Contains(TEXT("mig29")) || Def.MeshKey.Contains(TEXT("rafale")) || Def.MeshKey.Contains(TEXT("typhoon")) || Def.MeshKey.Contains(TEXT("j10")));
        BaseZ = bIsJet ? 1680.f : 1040.f;
        SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, BaseZ));
    }

    // Register solid buildings on the dynamic Navigation Grid so units route smoothly around them!
    if (IsBuilding())
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>())
            {
                PathSys->SetBuildingObstacle(GetActorLocation(), VisualRadius * 0.92f, true);
                bRegisteredNavObstacle = true;
            }
        }
    }
    if (!bConstructed)
    {
        ModelPivot->SetRelativeScale3D(FVector(1.f, 1.f, 0.14f));
    }
    ScanTimer = FMath::FRand() * 0.3f;
    CoverTimer = FMath::FRand() * 0.25f;
    SmokeTimer = FMath::FRandRange(0.4f, 1.1f);
    DustTimer = FMath::FRandRange(0.15f, 0.45f);
    ExhaustTimer = FMath::FRandRange(0.35f, 0.95f);
    GroundTraceTimer = FMath::FRandRange(0.05f, 0.25f);
    AnimPhase = FMath::FRandRange(0.f, 6.28f);
}

void AWW3Entity::BuildVisuals(const FWW3FactionDef& Faction)
{
    // 1. Gather ALL verified imported 3D StaticMeshes for this entity (uses LBS combat-posed sol_m_pose/sol_e_pose/sol_w_pose for infantry!)
    TArray<UStaticMesh*> LoadedMeshes;
    if (GM)
    {
        if (Def.SubMeshKeys.Num() > 0)
        {
            for (const FString& MK : Def.SubMeshKeys)
            {
                if (UStaticMesh* M = GM->ResolveMesh(MK, NAME_None)) LoadedMeshes.Add(M);
            }
        }
        if (LoadedMeshes.Num() == 0 && !Def.MeshKey.IsEmpty())
        {
            if (UStaticMesh* M = GM->ResolveMesh(Def.MeshKey, NAME_None)) LoadedMeshes.Add(M);
        }
        if (LoadedMeshes.Num() == 0)
        {
            FString SafeMesh = TEXT("/Game/Assets/BakedModels/tank/tank/StaticMeshes/tank");
            if (Def.Category == EWW3Category::Infantry)      SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/sol_m_pose/sol_m_pose/StaticMeshes/sol_m_pose");
            else if (Def.Category == EWW3Category::Building) SafeMesh = TEXT("/Game/Assets/BakedModels/b_barr/b_barr/StaticMeshes/b_barr");
            else if (Def.Category == EWW3Category::Aircraft) SafeMesh = TEXT("/Game/Assets/BakedModels/jet/jet/StaticMeshes/jet");
            else if (Def.Category == EWW3Category::Naval)    SafeMesh = TEXT("/Game/Assets/BakedModels/boat/boat/StaticMeshes/boat");
            if (UStaticMesh* M = GM->ResolveMesh(SafeMesh, NAME_None)) LoadedMeshes.Add(M);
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

    float TargetDim = 200.f;
    bool bScaleByHeight = false;
    switch (Def.Category)
    {
        case EWW3Category::Infantry:
            // Authentic CoH3 scale: soldiers ~150 UU so tanks (650-860 UU) look heavy & commanding!
            TargetDim = Def.bLeader ? 176.f : 148.f;
            bScaleByHeight = true;
            VisualRadius = Def.bLeader ? 75.f : 122.f;
            VisualHeight = TargetDim + 28.f;
            break;
        case EWW3Category::Vehicle:
            TargetDim = FMath::Clamp(Def.Radius * 54.f, 520.f, 920.f);
            VisualRadius = TargetDim * 0.56f;
            VisualHeight = FMath::Clamp(TargetDim * 0.44f, 220.f, 390.f);
            break;
        case EWW3Category::Aircraft:
            TargetDim = FMath::Clamp(Def.Radius * 58.f, 600.f, 1250.f);
            VisualRadius = TargetDim * 0.50f;
            VisualHeight = 260.f;
            break;
        case EWW3Category::Naval:
            TargetDim = FMath::Clamp(Def.Radius * 58.f, 700.f, 1550.f);
            VisualRadius = TargetDim * 0.50f;
            VisualHeight = 320.f;
            break;
        case EWW3Category::Building:
        default:
            TargetDim = FMath::Clamp(Def.Footprint * (GM ? GM->UUPerSimPx : 10.f), 680.f, 1580.f);
            VisualRadius = TargetDim * 0.56f;
            VisualHeight = FMath::Clamp(TargetDim * 0.58f, 390.f, 860.f);
            break;
    }

    const float UniformScale = TargetDim / (bScaleByHeight ? HeightZ : MaxHoriz);
    FVector MeshScale(UniformScale);

    // Fix infantry forward facing (+X) cleanly for our newly LBS combat-posed soldiers!
    bool bAlignYaw90 = (Def.Category == EWW3Category::Vehicle || Def.Category == EWW3Category::Aircraft || Def.Category == EWW3Category::Naval)
                    && (BoxSize.Y > BoxSize.X * 1.18f);
    if (Def.Category == EWW3Category::Infantry)
    {
        // glTF +Z forward imports into UE +Y forward -> rotate -90 around Z so soldiers face +X forward cleanly!
        bAlignYaw90 = true;
    }

    const float BottomZ = (float)CombinedBox.Min.Z * MeshScale.Z;
    const FRotator MeshRot = bAlignYaw90 ? FRotator(0.f, -90.f, 0.f) : FRotator::ZeroRotator;
    const FVector GroundOffset = MeshRot.RotateVector(FVector(-(float)BoxCenter.X * MeshScale.X, -(float)BoxCenter.Y * MeshScale.Y, 0.f));

    // Upgrade untextured plastic container buildings (e.g. Generator) with weathered CoH3 military steel PBR
    UMaterialInterface* MilContainerMat = nullptr;
    if (Def.Category == EWW3Category::Building && Def.MeshKey.Contains(TEXT("container")))
    {
        MilContainerMat = GM ? GM->GetMilContainerMaterial() : nullptr;
    }

    auto AttachSubMeshes = [&](USceneComponent* ParentComp, bool bUseBodyForFirst)
    {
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
                Comp->RegisterComponent();
                ExtraParts.Add(Comp);
            }
            Comp->SetStaticMesh(LoadedMeshes[i]);
            const int32 NumM = Comp->GetNumMaterials();
            if (MilContainerMat)
            {
                for (int32 mi = 0; mi < NumM; ++mi) Comp->SetMaterial(mi, MilContainerMat);
            }
            else
            {
                // Apply subtle ww3rts.dev 11c-look.js faction tint so real baked textures, camo & stars stay crisp!
                const FLinearColor TacticalFacCol = FLinearColor(
                    FMath::Clamp(Faction.Color.R * 0.60f, 0.05f, 0.48f),
                    FMath::Clamp(Faction.Color.G * 0.60f, 0.05f, 0.48f),
                    FMath::Clamp(Faction.Color.B * 0.60f, 0.05f, 0.48f),
                    1.f);
                const float TintStr = (Def.Category == EWW3Category::Building) ? 0.14f : (Def.Category == EWW3Category::Infantry ? (Def.bLeader ? 0.24f : 0.08f) : 0.12f);
                for (int32 mi = 0; mi < NumM; ++mi)
                {
                    if (UMaterialInterface* BaseM = Comp->GetMaterial(mi))
                    {
                        if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseM, this))
                        {
                            MID->SetVectorParameterValue(TEXT("FactionColor"), TacticalFacCol);
                            MID->SetScalarParameterValue(TEXT("FactionTintStrength"), TintStr);
                            Comp->SetMaterial(mi, MID);
                        }
                    }
                }
            }
            Comp->SetRelativeLocation(FVector(GroundOffset.X, GroundOffset.Y, -BottomZ));
            Comp->SetRelativeScale3D(MeshScale);
            Comp->SetRelativeRotation(MeshRot);
            Comp->SetVisibility(true);
        }
    };

    // 3. Infantry render as organic 4-Soldier CoH3 Tactical Fireteams (staggered loose skirmish wedge with jitter!)
    if (Def.Category == EWW3Category::Infantry && !Def.bLeader && LoadedMeshes.Num() > 0)
    {
        const FVector NomOffsets[4] = {
            FVector( 66.f,  -8.f, 0.f),  // Pointman
            FVector(-18.f, -74.f, 0.f),  // Left flanker
            FVector(-14.f,  72.f, 0.f),  // Right flanker
            FVector(-82.f,  14.f, 0.f)   // Squad NCO
        };
        const float NomYaws[4] = { -6.f, -24.f, 22.f, 11.f };

        for (int32 s = 0; s < 4; ++s)
        {
            BaseSquadOffsets[s] = NomOffsets[s] + FVector(FMath::FRandRange(-22.f, 22.f), FMath::FRandRange(-20.f, 20.f), 0.f);
            BaseSquadYaws[s]    = NomYaws[s] + FMath::FRandRange(-14.f, 14.f);
            BaseSquadScales[s]  = FMath::FRandRange(0.94f, 1.06f);

            USceneComponent* Piv = NewObject<USceneComponent>(this);
            Piv->SetupAttachment(ModelPivot);
            Piv->SetRelativeLocation(BaseSquadOffsets[s]);
            Piv->SetRelativeRotation(FRotator(0.f, BaseSquadYaws[s], 0.f));
            Piv->SetRelativeScale3D(FVector(BaseSquadScales[s]));
            Piv->RegisterComponent();
            SquadPivots.Add(Piv);

            if (s == 0)
            {
                Body->AttachToComponent(Piv, FAttachmentTransformRules::KeepRelativeTransform);
                AttachSubMeshes(Piv, true);
            }
            else
            {
                AttachSubMeshes(Piv, false);
            }
        }
    }
    else
    {
        AttachSubMeshes(ModelPivot, true);
    }

    // 3b. Mirror ww3rts.dev compound dressing on buildings (concrete slab, faction curb trim, waving flag, sandbags, radar!)
    if (IsBuilding())
    {
        BuildCompoundDressing(Faction);
    }
    // 3c. Dynamic spinning rotor hub overlay for all helicopters so blades spin realistically in flight!
    else if (Def.Category == EWW3Category::Aircraft && GM && GM->CubeMesh &&
             (Def.Cls == TEXT("heli") || Def.Key == TEXT("heli") || Def.Key == TEXT("airlift") ||
              Def.MeshKey.Contains(TEXT("heli")) || Def.MeshKey.Contains(TEXT("apache")) ||
              Def.MeshKey.Contains(TEXT("uh60")) || Def.MeshKey.Contains(TEXT("mi8")) ||
              Def.MeshKey.Contains(TEXT("mi24")) || Def.MeshKey.Contains(TEXT("mi28")) ||
              Def.MeshKey.Contains(TEXT("ka52")) || Def.MeshKey.Contains(TEXT("ah1"))))
    {
        RotorPivot = NewObject<USceneComponent>(this);
        RotorPivot->SetupAttachment(ModelPivot);
        RotorPivot->SetRelativeLocation(FVector(VisualRadius * 0.06f, 0.f, VisualHeight * 0.94f));
        RotorPivot->RegisterComponent();

        UMaterialInterface* RotorMat = GM->GetMilContainerMaterial() ? GM->GetMilContainerMaterial() : GM->BaseMaterial.Get();
        const float Span = FMath::Clamp(VisualRadius * 1.65f / 100.f, 4.5f, 9.5f);
        for (int32 b = 0; b < 2; ++b)
        {
            UStaticMeshComponent* Blade = NewObject<UStaticMeshComponent>(this);
            Blade->SetupAttachment(RotorPivot);
            Blade->SetStaticMesh(GM->CubeMesh);
            Blade->SetRelativeRotation(FRotator(0.f, b * 90.f, 0.f));
            Blade->SetRelativeScale3D(FVector(Span, 0.22f, 0.04f));
            Blade->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Blade->CastShadow = true;
            if (RotorMat)
            {
                if (UMaterialInstanceDynamic* RM = UMaterialInstanceDynamic::Create(RotorMat, this))
                {
                    RM->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.08f, 0.09f, 0.08f, 1.f));
                    Blade->SetMaterial(0, RM);
                }
            }
            Blade->RegisterComponent();
            CompoundProps.Add(Blade);
        }
    }

    // 4. Sleek CoH3 ground selection ring + directional cover-status indicator ring
    FactionRingColor = (Team == 0) ? FLinearColor(0.24f, 0.96f, 0.44f, 0.92f) : FLinearColor(0.96f, 0.28f, 0.22f, 0.92f);
    if (GM && GM->PlaneMesh)
    {
        SelectRing->SetStaticMesh(GM->PlaneMesh);
        SelectRing->SetRelativeLocation(FVector(0.f, 0.f, 8.f));
        const float RingDim = (VisualRadius * 2.25f) / 100.f;
        SelectRing->SetRelativeScale3D(FVector(RingDim, RingDim, 1.f));
        if (UMaterialInterface* RingMat = GM->GetTacticalRingMaterial())
        {
            RingMID = UMaterialInstanceDynamic::Create(RingMat, this);
            RingMID->SetVectorParameterValue(TEXT("Color"), FactionRingColor);
            SelectRing->SetMaterial(0, RingMID);

            CoverRing->SetStaticMesh(GM->PlaneMesh);
            CoverRing->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
            const float CovDim = (VisualRadius * 1.65f) / 100.f;
            CoverRing->SetRelativeScale3D(FVector(CovDim, CovDim, 1.f));
            CoverRingMID = UMaterialInstanceDynamic::Create(RingMat, this);
            CoverRingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.95f, 0.80f, 0.18f, 0.65f));
            CoverRing->SetMaterial(0, CoverRingMID);
        }
        SelectRing->SetVisibility(false);
        CoverRing->SetVisibility(false);
    }
}

int32 AWW3Entity::GetAliveSquadMembers() const
{
    if (Def.Category != EWW3Category::Infantry || Def.bLeader) return IsAlive() ? 1 : 0;
    return FMath::Clamp(FMath::CeilToInt(GetHealthRatio() * 4.f), 1, 4);
}

void AWW3Entity::UpdateSquadAndPostureVisuals(float Dt)
{
    RecoilAlpha = FMath::Max(0.f, RecoilAlpha - Dt * 4.8f);

    if (Def.Category == EWW3Category::Infantry && SquadPivots.Num() == 4)
    {
        const int32 AliveCount = GetAliveSquadMembers();
        if (AliveCount < LastAliveMembers && GM)
        {
            // Individual soldier casualty dust puff!
            const int32 FallenIdx = FMath::Clamp(LastAliveMembers - 1, 0, 3);
            if (SquadPivots.IsValidIndex(FallenIdx) && SquadPivots[FallenIdx])
            {
                GM->SpawnDustPuff(SquadPivots[FallenIdx]->GetComponentLocation() + FVector(0.f, 0.f, 25.f), 55.f, 0.9f);
            }
            LastAliveMembers = AliveCount;
        }

        const bool bCrouched = bInDugout || (CurrentCover != EWW3CoverLevel::None) || IsSuppressed();
        const float TargetZScale = IsPinned() ? 0.54f : (bCrouched ? 0.72f : 1.0f);
        const float StrideFreq = bIsCurrentlyMoving ? 10.8f : 2.1f;
        AnimPhase += Dt * StrideFreq;

        // Ground Cover-Status Ring feedback (Amber=Light, Green=Heavy, Cyan=Dugout)
        if (CoverRing && CoverRingMID)
        {
            const bool bShowCov = (CurrentCover != EWW3CoverLevel::None || bInDugout);
            CoverRing->SetVisibility(bShowCov);
            if (bShowCov)
            {
                FLinearColor CovCol(0.95f, 0.80f, 0.18f, 0.68f);
                if (bInDugout || CurrentCover == EWW3CoverLevel::Dugout) CovCol = FLinearColor(0.24f, 0.82f, 0.98f, 0.75f);
                else if (CurrentCover == EWW3CoverLevel::Heavy)          CovCol = FLinearColor(0.22f, 0.90f, 0.38f, 0.72f);
                CoverRingMID->SetVectorParameterValue(TEXT("Color"), CovCol);
            }
        }

        for (int32 i = 0; i < SquadPivots.Num(); ++i)
        {
            USceneComponent* Piv = SquadPivots[i];
            if (!Piv) continue;
            const bool bShow = (i < AliveCount);
            Piv->SetVisibility(bShow, true);
            if (!bShow) continue;

            const float Ph = AnimPhase + i * 1.65f;
            const float Breathe = bIsCurrentlyMoving ? 0.f : (FMath::Sin(Ph * 0.85f) * 0.022f);
            FVector CurS = Piv->GetRelativeScale3D();
            CurS.X = BaseSquadScales[i];
            CurS.Y = BaseSquadScales[i];
            CurS.Z = FMath::FInterpTo(CurS.Z, BaseSquadScales[i] * (TargetZScale + Breathe), Dt, 8.f);
            Piv->SetRelativeScale3D(CurS);

            // Organic sprint stride bob, idle breathing/aiming scan, crouching behind cover, & firing recoil!
            const float BobZ = bIsCurrentlyMoving ? FMath::Abs(FMath::Sin(Ph)) * 15.f : (bCrouched ? -8.f : 0.f);
            const float IdleAimPitch = bIsCurrentlyMoving ? -10.f : (bCrouched ? -12.f : FMath::Sin(Ph * 0.6f) * 2.5f);
            const float LeanPitch = (IsPinned() ? -38.f : IdleAimPitch) + RecoilAlpha * 7.f;
            const float IdleScanYaw = (bIsCurrentlyMoving || AttackTarget.IsValid()) ? 0.f : (FMath::Sin(Ph * 0.38f + i * 2.1f) * 14.f);
            const float StrideRoll = bIsCurrentlyMoving ? FMath::Sin(Ph) * 6.0f : (FMath::Cos(Ph * 0.55f) * 1.4f);
            const float RecoilBack = -RecoilAlpha * 9.f;

            Piv->SetRelativeLocation(BaseSquadOffsets[i] + FVector(RecoilBack, 0.f, BobZ));
            Piv->SetRelativeRotation(FRotator(LeanPitch, BaseSquadYaws[i] + IdleScanYaw, StrideRoll));
            if (SkelParts.IsValidIndex(i) && SkelParts[i])
            {
                SkelParts[i]->SetPlayRate(bIsCurrentlyMoving ? 1.25f : (RecoilAlpha > 0.1f ? 0.65f : 0.18f));
            }
        }
    }
    else if (Def.Category == EWW3Category::Vehicle && ModelPivot)
    {
        // Hyper-Realistic 4-Point Spring-Damper Vehicle Suspension + Cannon Recoil + Engine Vibration + Diesel Exhaust + Track Dust!
        AnimPhase += Dt * (bIsCurrentlyMoving ? 15.0f : 5.4f);
        const float EngineHumZ = bIsCurrentlyMoving ? FMath::Sin(AnimPhase) * 2.2f : FMath::Sin(AnimPhase) * 0.55f;
        const float RecoilSlide = -RecoilAlpha * 24.f;
        ModelPivot->SetRelativeLocation(FVector(RecoilSlide, 0.f, EngineHumZ + Suspension.HeaveUU));
        ModelPivot->SetRelativeRotation(FRotator(Suspension.PitchDeg, 0.f, Suspension.RollDeg + (bIsCurrentlyMoving ? FMath::Sin(AnimPhase * 0.5f) * 0.65f : 0.f)));

        // Subtle continuous diesel exhaust puffs from rear engine deck (idle & moving)
        ExhaustTimer -= Dt;
        if (ExhaustTimer <= 0.f && GM)
        {
            ExhaustTimer = bIsCurrentlyMoving ? FMath::FRandRange(0.26f, 0.48f) : FMath::FRandRange(0.65f, 1.30f);
            const FVector Fwd = GetActorForwardVector().GetSafeNormal2D();
            const FVector Right = GetActorRightVector().GetSafeNormal2D();
            const FVector ExhaustPos = GetActorLocation() - Fwd * (VisualRadius * 0.74f) + Right * (VisualRadius * 0.24f) + FVector(0.f, 0.f, VisualHeight * 0.42f);
            GM->SpawnSmokePuff(ExhaustPos, bIsCurrentlyMoving ? VisualRadius * 0.24f : VisualRadius * 0.16f, bIsCurrentlyMoving ? 0.85f : 0.65f);
        }

        if (bIsCurrentlyMoving && GM)
        {
            DustTimer -= Dt;
            if (DustTimer <= 0.f)
            {
                DustTimer = FMath::FRandRange(0.18f, 0.34f);
                const FVector Fwd = GetActorForwardVector().GetSafeNormal2D();
                const FVector Right = GetActorRightVector().GetSafeNormal2D();
                const FVector RearL = GetActorLocation() - Fwd * (VisualRadius * 0.82f) - Right * (VisualRadius * 0.38f) + FVector(0.f, 0.f, 16.f);
                const FVector RearR = GetActorLocation() - Fwd * (VisualRadius * 0.82f) + Right * (VisualRadius * 0.38f) + FVector(0.f, 0.f, 16.f);
                GM->SpawnDustPuff(RearL, VisualRadius * 0.36f, 1.15f);
                GM->SpawnDustPuff(RearR, VisualRadius * 0.36f, 1.15f);
                if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
                {
                    Aud->PlayEnginePulse((Def.Cls == TEXT("harv") || Def.Cls == TEXT("dozer")) ? TEXT("truck") : TEXT("tank"), GetActorLocation(), 0.22f);
                }
            }
        }
    }
    else if (Def.Category == EWW3Category::Aircraft && ModelPivot)
    {
        // Spinning helicopter main rotor + aerodynamic cyclic pitch & bank!
        if (RotorPivot)
        {
            RotorPivot->AddLocalRotation(FRotator(0.f, 1380.f * Dt, 0.f));
        }
        BankAngle = FMath::FInterpTo(BankAngle, 0.f, Dt, 2.8f);
        const float ForwardSpeedNorm = FMath::Clamp(CurrentVel2D.Size() / 900.f, 0.f, 1.f);
        const float CyclicPitch = RotorPivot ? (-ForwardSpeedNorm * 11.5f) : (bIsCurrentlyMoving ? -3.5f : 0.f);
        ModelPivot->SetRelativeRotation(FRotator(CyclicPitch, 0.f, BankAngle));
    }
    else if (IsBuilding() && FlagBannerMesh)
    {
        // Subtle live wind flutter on compound flagpole banners (matches ww3rts.dev animated flags!)
        AnimPhase += Dt * 4.5f;
        FlagBannerMesh->SetRelativeRotation(FRotator(0.f, FMath::Sin(AnimPhase) * 14.f, FMath::Cos(AnimPhase * 1.4f) * 3.5f));
    }

    // Damaged vehicles & buildings emit CoH3 dark battle smoke
    if (!bDead && (IsBuilding() || Def.Category == EWW3Category::Vehicle) && GetHealthRatio() < 0.50f)
    {
        SmokeTimer -= Dt;
        if (SmokeTimer <= 0.f && GM)
        {
            SmokeTimer = FMath::FRandRange(0.45f, 0.95f);
            GM->SpawnSmokePuff(GetActorLocation() + FVector(FMath::FRandRange(-75.f, 75.f), FMath::FRandRange(-75.f, 75.f), VisualHeight * 0.48f),
                               VisualRadius * 0.62f, 1.75f);
        }
    }
}

float AWW3Entity::RangeUU() const
{
    const float K = GM ? GM->UUPerSimPx : 10.f;
    return FMath::Max(420.f, Def.Weapon.Range * K);
}

float AWW3Entity::SightRadiusUU() const
{
    if (IsBuilding()) return Def.Key == TEXT("radar") ? 6500.f : 3800.f;
    if (Def.Category == EWW3Category::Aircraft) return 5600.f;
    return FMath::Max(2800.f, RangeUU() * 1.40f);
}

bool AWW3Entity::IsSuppressed() const { return Suppression >= UWW3CombatSubsystem::SuppressedThreshold; }
bool AWW3Entity::IsPinned() const { return Suppression >= UWW3CombatSubsystem::PinnedThreshold; }
EWW3SuppressionState AWW3Entity::GetSuppressionState() const { return UWW3CombatSubsystem::ClassifySuppression(Suppression); }

void AWW3Entity::SetSelected(bool bNew)
{
    bSelected = bNew;
    if (SelectRing)
    {
        SelectRing->SetVisibility(bNew);
    }
}

void AWW3Entity::AwardKill()
{
    ++KillCount;
    const int32 NewRank = (KillCount >= 6) ? 3 : (KillCount >= 3 ? 2 : (KillCount >= 1 ? 1 : 0));
    if (NewRank > VetRank)
    {
        VetRank = NewRank;
        // Veterancy promotion heals 15% and raises MaxHP by +8%
        MaxHealth *= 1.08f;
        Health = FMath::Min(MaxHealth, Health + MaxHealth * 0.15f);
        if (GM)
        {
            GM->SpawnImpactFX(GetActorLocation() + FVector(0.f, 0.f, VisualHeight * 0.7f), 110.f, FLinearColor(1.f, 0.85f, 0.22f), 0.65f);
        }
    }
}

void AWW3Entity::OrderMove(const FVector& Dest, bool bInAttackMove)
{
    if (IsBuilding()) { RallyPoint = Dest; bHasRally = true; return; }
    if (bInDugout) { bInDugout = false; CurrentCover = EWW3CoverLevel::None; }
    MoveTarget = FVector(Dest.X, Dest.Y, BaseZ);
    bHasMove = true;
    bAttackMove = bInAttackMove;
    bGuardOrder = false;
    if (!bInAttackMove) AttackTarget = nullptr;
    BuildSite = nullptr;
    RequestPathTo(MoveTarget, Def.Cls == TEXT("harv") || Def.Cls == TEXT("dozer"));
}

void AWW3Entity::OrderAttack(AWW3Entity* Target)
{
    if (IsBuilding() || !IsCombatUnit() || !Target) return;
    AttackTarget = Target;
    bHasMove = false;
    bGuardOrder = false;
    BuildSite = nullptr;
    RequestPathTo(Target->GetActorLocation(), false);
}

void AWW3Entity::OrderGuard(const FVector& Anchor)
{
    if (IsBuilding()) return;
    bGuardOrder = true;
    GuardAnchor = FVector(Anchor.X, Anchor.Y, BaseZ);
    MoveTarget = GuardAnchor;
    bHasMove = true;
    bAttackMove = true;
    BuildSite = nullptr;
    RequestPathTo(MoveTarget, false);
}

void AWW3Entity::OrderStop()
{
    bHasMove = false;
    bGuardOrder = false;
    AttackTarget = nullptr;
    BuildSite = nullptr;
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
    SmokeCooldown = 22.f;
    GM->SpawnSmokeZone(GetActorLocation(), 760.f, 14.f);
    GM->PushFloatingCombatText(TEXT("SMOKE SCREEN!"), GetActorLocation() + FVector(0, 0, VisualHeight + 60.f), FLinearColor(0.76f, 0.86f, 0.96f, 1.f), 1.6f);
    return true;
}

bool AWW3Entity::ToggleRepair()
{
    if (!IsBuilding() || !IsAlive() || !bConstructed) return false;
    bIsRepairing = !bIsRepairing;
    return bIsRepairing;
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
    if (GM)
    {
        const TCHAR* Tag = (NewKit == EWW3VehicleKit::DozerBlade) ? TEXT("DOZER KIT") : (NewKit == EWW3VehicleKit::SlatCage ? TEXT("SLAT CAGE") : TEXT("HEAVY ARMOR"));
        GM->PushFloatingCombatText(Tag, GetActorLocation() + FVector(0, 0, VisualHeight + 70.f), FLinearColor(0.96f, 0.82f, 0.30f, 1.f), 1.8f);
    }
    RebuildAttachmentVisuals();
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

    UMaterialInterface* SteelMat = GM->GetMilContainerMaterial() ? GM->GetMilContainerMaterial() : GM->BaseMaterial.Get();
    auto AddPart = [&](UStaticMesh* Mesh, const FVector& RelLoc, const FRotator& RelRot, const FVector& RelScale, const FLinearColor& Tint)
    {
        if (!Mesh) return;
        UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this);
        Comp->SetupAttachment(ModelPivot);
        Comp->SetStaticMesh(Mesh);
        Comp->SetRelativeLocation(RelLoc);
        Comp->SetRelativeRotation(RelRot);
        Comp->SetRelativeScale3D(RelScale);
        Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Comp->CastShadow = true;
        if (SteelMat)
        {
            if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(SteelMat, this))
            {
                MID->SetVectorParameterValue(TEXT("FactionColor"), Tint);
                MID->SetVectorParameterValue(TEXT("Color"), Tint);
                Comp->SetMaterial(0, MID);
            }
        }
        Comp->RegisterComponent();
        AttachmentParts.Add(Comp);
    };

    const float R = VisualRadius;
    const float H = VisualHeight;

    // 1. Visible 3D Vehicle Field Kits
    if (VehicleKit == EWW3VehicleKit::DozerBlade)
    {
        // Angled front steel bulldozer plow across front glacis
        AddPart(GM->CubeMesh, FVector(R * 0.92f, 0.f, H * 0.24f), FRotator(-24.f, 0.f, 0.f), FVector(0.28f, R * 0.019f, H * 0.0048f), FLinearColor(0.42f, 0.39f, 0.30f, 1.f));
        AddPart(GM->CubeMesh, FVector(R * 0.72f, -R * 0.42f, H * 0.22f), FRotator(0.f, 0.f, 0.f), FVector(0.45f, 0.14f, 0.16f), FLinearColor(0.26f, 0.25f, 0.22f, 1.f));
        AddPart(GM->CubeMesh, FVector(R * 0.72f,  R * 0.42f, H * 0.22f), FRotator(0.f, 0.f, 0.f), FVector(0.45f, 0.14f, 0.16f), FLinearColor(0.26f, 0.25f, 0.22f, 1.f));
    }
    else if (VehicleKit == EWW3VehicleKit::SlatCage)
    {
        // Protective anti-ATGM / anti-drone cage rails wrapping sides & rear
        AddPart(GM->CubeMesh, FVector(0.f, -R * 0.78f, H * 0.42f), FRotator::ZeroRotator, FVector(R * 0.016f, 0.08f, H * 0.0042f), FLinearColor(0.28f, 0.31f, 0.26f, 1.f));
        AddPart(GM->CubeMesh, FVector(0.f,  R * 0.78f, H * 0.42f), FRotator::ZeroRotator, FVector(R * 0.016f, 0.08f, H * 0.0042f), FLinearColor(0.28f, 0.31f, 0.26f, 1.f));
        AddPart(GM->CubeMesh, FVector(-R * 0.88f, 0.f, H * 0.44f), FRotator::ZeroRotator, FVector(0.08f, R * 0.015f, H * 0.0042f), FLinearColor(0.28f, 0.31f, 0.26f, 1.f));
    }
    else if (VehicleKit == EWW3VehicleKit::HeavyArmor)
    {
        // Heavy ERA / composite spaced cheek blocks
        AddPart(GM->CubeMesh, FVector(R * 0.10f, -R * 0.74f, H * 0.36f), FRotator::ZeroRotator, FVector(R * 0.014f, 0.26f, H * 0.0036f), FLinearColor(0.32f, 0.34f, 0.28f, 1.f));
        AddPart(GM->CubeMesh, FVector(R * 0.10f,  R * 0.74f, H * 0.36f), FRotator::ZeroRotator, FVector(R * 0.014f, 0.26f, H * 0.0036f), FLinearColor(0.32f, 0.34f, 0.28f, 1.f));
    }

    // 2. Visible 3D Modular Roof Turrets
    if (RoofTurret == EWW3RoofTurret::SAM)
    {
        // Pedestal + twin angled SAM missile pods
        AddPart(GM->CylinderMesh, FVector(-R * 0.10f, 0.f, H * 0.96f), FRotator::ZeroRotator, FVector(0.75f, 0.75f, 0.50f), FLinearColor(0.24f, 0.30f, 0.32f, 1.f));
        AddPart(GM->CylinderMesh, FVector(-R * 0.05f, -44.f, H * 1.18f), FRotator(62.f, 0.f, 0.f), FVector(0.24f, 0.24f, 1.15f), FLinearColor(0.30f, 0.46f, 0.32f, 1.f));
        AddPart(GM->CylinderMesh, FVector(-R * 0.05f,  44.f, H * 1.18f), FRotator(62.f, 0.f, 0.f), FVector(0.24f, 0.24f, 1.15f), FLinearColor(0.30f, 0.46f, 0.32f, 1.f));
    }
    else if (RoofTurret == EWW3RoofTurret::Bunker)
    {
        AddPart(GM->CubeMesh, FVector(-R * 0.05f, 0.f, H * 1.04f), FRotator::ZeroRotator, FVector(1.35f, 1.25f, 0.72f), FLinearColor(0.36f, 0.35f, 0.30f, 1.f));
    }
    else if (RoofTurret == EWW3RoofTurret::Tower)
    {
        AddPart(GM->CylinderMesh, FVector(-R * 0.12f, 0.f, H * 1.22f), FRotator::ZeroRotator, FVector(0.28f, 0.28f, 1.45f), FLinearColor(0.32f, 0.36f, 0.40f, 1.f));
        AddPart(GM->CubeMesh, FVector(-R * 0.12f, 0.f, H * 1.72f), FRotator::ZeroRotator, FVector(0.55f, 1.15f, 0.26f), FLinearColor(0.52f, 0.56f, 0.58f, 1.f));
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
    FactionRingColor = (Team == 0) ? FLinearColor(0.24f, 0.96f, 0.44f, 0.92f) : FLinearColor(0.96f, 0.28f, 0.22f, 0.92f);
    if (RingMID) RingMID->SetVectorParameterValue(TEXT("Color"), FactionRingColor);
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
    return false;
}

int32 AWW3Entity::UnloadCarriedUnits(const FVector& DropLoc)
{
    if (!GM) return 0;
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
        OutRefund = U->CostFunds * F->CostMod;
        if (FWW3TeamState* T = GM->GetTeam(Team)) T->Funds += OutRefund;
    }
    return true;
}

void AWW3Entity::OrderRetreat()
{
    if (IsBuilding() || !GM) return;
    bInDugout = false;
    CurrentCover = EWW3CoverLevel::None;
    AttackTarget = nullptr;
    BuildSite = nullptr;
    RoutTimer = 6.0f;
    if (AWW3Entity* HQ = GM->FindHQ(Team))
    {
        MoveTarget = HQ->GetActorLocation() + FVector(FMath::FRandRange(-750.f, 750.f), FMath::FRandRange(-750.f, 750.f), 0.f);
        MoveTarget.Z = BaseZ;
        bHasMove = true;
        RequestPathTo(MoveTarget, true);
    }
}

void AWW3Entity::OrderBuild(AWW3Entity* Site)
{
    BuildSite = Site;
    if (Site)
    {
        const FVector Dir = (GetActorLocation() - Site->GetActorLocation()).GetSafeNormal2D();
        MoveTarget = Site->GetActorLocation() + (Dir.IsNearlyZero() ? FVector(1.f, 0.f, 0.f) : Dir) * (Site->GetSelectRadius() + 180.f);
        MoveTarget.Z = BaseZ;
        bHasMove = true;
        RequestPathTo(MoveTarget, false);
    }
}

EWW3NavDomain AWW3Entity::GetNavDomain() const
{
    if (Def.Category == EWW3Category::Aircraft) return EWW3NavDomain::Aircraft;
    if (Def.Category == EWW3Category::Naval)    return EWW3NavDomain::Naval;
    if (Def.Category == EWW3Category::Infantry) return EWW3NavDomain::Infantry;
    return EWW3NavDomain::GroundVehicle;
}

void AWW3Entity::RequestPathTo(const FVector& DestWorld, bool bAvoidThreat)
{
    PathWaypoints.Reset();
    PathWaypointIdx = 0;
    PathReplanTimer = 1.6f;

    UWorld* W = GetWorld();
    if (!W)
    {
        PathWaypoints.Add(DestWorld);
        return;
    }
    if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
    {
        const EWW3NavDomain Dom = GetNavDomain();
        const FVector SafeDest = PathSys->ClampToNearestTraversable(DestWorld, Dom, 18);
        MoveTarget.X = SafeDest.X;
        MoveTarget.Y = SafeDest.Y;
        PathSys->FindPath(GetActorLocation(), SafeDest, Dom, PathWaypoints, Team, bAvoidThreat);
    }
    if (PathWaypoints.IsEmpty())
    {
        PathWaypoints.Add(DestWorld);
    }
}

void AWW3Entity::BuildCompoundDressing(const FWW3FactionDef& Faction)
{
    if (!GM || !ModelPivot) return;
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

    // 1. Weathered concrete compound foundation pad (mirrors ww3rts.dev BLD_SLAB!)
    const float SlabHalf = FMath::Clamp(R * 1.12f, 440.f, 1080.f);
    AddProp(GM->CubeMesh, FVector(0.f, 0.f, -8.f), FRotator::ZeroRotator, FVector(SlabHalf * 2.f / 100.f, SlabHalf * 2.f / 100.f, 0.24f), ConcMat);

    // 2. Crisp faction-colored perimeter curb band around slab (exact ww3rts.dev step_22/step_24 signature look!)
    const FLinearColor TrimCol = FLinearColor(
        FMath::Clamp(Faction.Color.R * 0.72f, 0.08f, 0.78f),
        FMath::Clamp(Faction.Color.G * 0.72f, 0.08f, 0.78f),
        FMath::Clamp(Faction.Color.B * 0.72f, 0.08f, 0.78f),
        1.f);
    const float CurbLen = SlabHalf * 2.02f / 100.f;
    AddProp(GM->CubeMesh, FVector(0.f,  SlabHalf, 7.f), FRotator::ZeroRotator, FVector(CurbLen, 0.28f, 0.14f), GM->BaseMaterial, &TrimCol);
    AddProp(GM->CubeMesh, FVector(0.f, -SlabHalf, 7.f), FRotator::ZeroRotator, FVector(CurbLen, 0.28f, 0.14f), GM->BaseMaterial, &TrimCol);
    AddProp(GM->CubeMesh, FVector( SlabHalf, 0.f, 7.f), FRotator::ZeroRotator, FVector(0.28f, CurbLen, 0.14f), GM->BaseMaterial, &TrimCol);
    AddProp(GM->CubeMesh, FVector(-SlabHalf, 0.f, 7.f), FRotator::ZeroRotator, FVector(0.28f, CurbLen, 0.14f), GM->BaseMaterial, &TrimCol);

    // 3. Tall metallic flagpole with animated faction banner at front-left compound corner (non-turret buildings!)
    if (Def.Key != TEXT("turret") && Def.Key != TEXT("sam"))
    {
        const FVector PoleBase(SlabHalf * 0.78f, -SlabHalf * 0.78f, 0.f);
        const float PoleH = FMath::Clamp(H * 1.15f, 460.f, 820.f);
        AddProp(GM->CylinderMesh, PoleBase + FVector(0.f, 0.f, PoleH * 0.5f), FRotator::ZeroRotator, FVector(0.14f, 0.14f, PoleH / 100.f), SteelMat);
        FlagBannerMesh = AddProp(GM->CubeMesh, PoleBase + FVector(-95.f, 0.f, PoleH - 68.f), FRotator::ZeroRotator, FVector(1.85f, 0.08f, 1.05f), GM->BaseMaterial, &TrimCol);
    }

    // 4. Compound perimeter dressing (sandbags, fuel drums, supply crates, HQ radar dish) matching ww3rts.dev!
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
        if (UStaticMesh* Barrel = GM->ResolveMesh(TEXT("/Game/Assets/BakedModels/barrel/barrel/StaticMeshes/barrel"), NAME_None))
        {
            const float MaxH = FMath::Max<float>((float)Barrel->GetBounds().BoxExtent.Z * 2.f, 1.f);
            const float S = 115.f / MaxH;
            AddProp(Barrel, FVector(-SlabHalf * 0.74f, SlabHalf * 0.72f, 6.f), FRotator::ZeroRotator, FVector(S), nullptr);
            AddProp(Barrel, FVector(-SlabHalf * 0.62f, SlabHalf * 0.76f, 6.f), FRotator(0.f, 40.f, 0.f), FVector(S), nullptr);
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
    else if (Def.Category == EWW3Category::Infantry && !bInDugout)
    {
        // Shockwave pushes exposed infantry & increases suppression
        CurrentVel2D += FVector2D(LinVel.X, LinVel.Y) * 0.55f;
        Suppression = FMath::Min(1.f, Suppression + FMath::Clamp(LinVel.Size() / 350.f, 0.f, 0.45f));
    }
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
    if (!IsAlive() || !GM) return;

    // Cinematic Test Lab Stage Freeze: hold units in place so user can position & order BOTH armies cleanly!
    if (GM->MatchMode == EWW3MatchMode::TestRange && GM->bTestRangeStageFreeze)
    {
        return;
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
        TickProduction(Dt);
        if (Def.Weapon.Damage > 0.f) TickCombat(Dt);
        return;
    }

    if (SmokeCooldown > 0.f) SmokeCooldown = FMath::Max(0.f, SmokeCooldown - Dt);
    if (ShootScootReverseTimer > 0.f) ShootScootReverseTimer = FMath::Max(0.f, ShootScootReverseTimer - Dt);

    // Clear finished build site reference cleanly so Dozer returns to idle
    if (BuildSite.IsValid() && (!BuildSite->IsAlive() || BuildSite->bConstructed))
    {
        BuildSite = nullptr;
    }

    // Guard order: if pulled far from guard anchor, return smoothly
    if (bGuardOrder && !AttackTarget.IsValid() && !bHasMove && FVector::DistSquared2D(GetActorLocation(), GuardAnchor) > FMath::Square(750.f))
    {
        MoveTarget = GuardAnchor;
        bHasMove = true;
        bAttackMove = true;
    }

    TickMoraleAndSupply(Dt);
    TickCombat(Dt);
    TickMovement(Dt);
}

void AWW3Entity::TickConstruction(float Dt)
{
    bool bDozerNear = false;
    for (AWW3Entity* E : GM->Entities)
    {
        if (E && E->IsAlive() && E->Team == Team && E->Def.Cls == TEXT("dozer") &&
            FVector::DistSquared2D(E->GetActorLocation(), GetActorLocation()) < FMath::Square(VisualRadius + 620.f))
        {
            bDozerNear = true;
            break;
        }
    }

    const FWW3TeamState* TS = GM->GetTeamConst(Team);
    const float SurgeMult = (TS && TS->SurgeProdTimer > 0.f) ? 2.0f : ((TS && TS->SurgeRetoolTimer > 0.f) ? 0.70f : 1.0f);
    const float GodMult = (GM->MatchMode == EWW3MatchMode::TestRange && GM->bGodInstBuild) ? 12.f : 1.f;
    const float Rate = (1.f / FMath::Max(1.f, Def.BuildTimeSec)) * (bDozerNear ? 1.85f : 0.45f) * SurgeMult * GodMult;
    const float Before = BuildProgress;
    BuildProgress = FMath::Min(1.f, BuildProgress + Rate * Dt);
    Health = FMath::Min(MaxHealth, Health + (BuildProgress - Before) * MaxHealth * 0.9f);
    ModelPivot->SetRelativeScale3D(FVector(1.f, 1.f, FMath::Lerp(0.14f, 1.f, BuildProgress)));

    SmokeTimer -= Dt;
    if (SmokeTimer <= 0.f)
    {
        SmokeTimer = 0.65f;
        GM->SpawnDustPuff(GetActorLocation() + FVector(FMath::FRandRange(-180.f, 180.f), FMath::FRandRange(-180.f, 180.f), 35.f), VisualRadius * 0.45f, 1.1f);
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
                Aud->PlayFactionVO(FactionKey, TEXT("build_ready"), 0.85f);
                Aud->PlayUISFX(TEXT("confirm"), 0.55f);
            }
        }
    }
}

void AWW3Entity::TickProduction(float Dt)
{
    if (Queue.Num() == 0) return;
    const FWW3TeamState* T = GM->GetTeamConst(Team);
    float Speed = (T && T->HasLowPower()) ? 0.5f : 1.f;
    if (T && T->SurgeProdTimer > 0.f) Speed *= 2.0f;
    else if (T && T->SurgeRetoolTimer > 0.f) Speed *= 0.70f;
    if (T && T->PermanentPlan == EWW3BattlePlan::TotalMobilization) Speed *= 1.25f;
    if (GM->MatchMode == EWW3MatchMode::TestRange && GM->bGodInstBuild) Speed *= 12.f;
    FWW3ProductionItem& Item = Queue[0];
    Item.Remaining -= Dt * Speed;
    if (Item.Remaining <= 0.f)
    {
        const FName Key = Item.UnitKey;
        Queue.RemoveAt(0);
        GM->OnProductionComplete(this, Key);
    }
}

void AWW3Entity::TickMoraleAndSupply(float Dt)
{
    UWorld* W = GetWorld();
    const FWW3FactionDef* F = GM->GetFaction(FactionKey);
    const EWW3MoraleDoctrine Doctrine = F ? UWW3MoraleSubsystem::ResolveDoctrine(F->Morale.Key) : EWW3MoraleDoctrine::Professional;

    if (UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr)
    {
        bInSupplyArea = (GM->MatchMode == EWW3MatchMode::TestRange) || Terr->IsInSupplyArea(Team, GetActorLocation());
        if (bInSupplyArea && MaxAmmo > 0.f && Ammo < MaxAmmo)
        {
            Ammo = FMath::Min(MaxAmmo, Ammo + Dt * 2.5f);
        }
        if (Def.Category == EWW3Category::Infantry && Health < MaxHealth && Terr->IsNearFriendlyHospital(Team, GetActorLocation()))
        {
            Health = FMath::Min(MaxHealth, Health + MaxHealth * 0.02f * Dt);
        }
        if (Def.Cls == TEXT("dozer"))
        {
            Terr->RepairCraterAt(GetActorLocation(), Dt * 0.40f);
        }
    }

    // Repair Revetment (Rev:REP): +12 HP/s repair + ammo refill within 1400 UU
    if (GM->IsNearFriendlyRevetment(Team, EWW3RevetmentKind::Repair, GetActorLocation()))
    {
        if (Health < MaxHealth) Health = FMath::Min(MaxHealth, Health + 12.f * Dt);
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
        if (UWW3CombatSubsystem* Combat = W ? W->GetSubsystem<UWW3CombatSubsystem>() : nullptr)
        {
            const FVector ThreatLoc = AttackTarget.IsValid() ? AttackTarget->GetActorLocation() : FVector::ZeroVector;
            CurrentCover = (Def.Category == EWW3Category::Infantry)
                ? Combat->EvaluateCoverAt(GetActorLocation(), ThreatLoc, bInDugout, bInGarrison)
                : EWW3CoverLevel::None;
        }
    }

    const float CoverRecoveryMult = (CurrentCover != EWW3CoverLevel::None) ? 1.45f : 1.f;
    Suppression = FMath::Max(0.f, Suppression - UWW3CombatSubsystem::SuppressionDecaySec * CoverRecoveryMult * Dt);
    if (!IsSuppressed())
    {
        Morale = FMath::Min(100.f, Morale + 3.0f * Dt * (F ? F->Morale.Courage : 1.f));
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
    else if (MorSub && Def.Category == EWW3Category::Infantry &&
             MorSub->ShouldUnitRout(Doctrine, GetMoraleRatio(), bInSupplyArea, bInLeaderAura, bFearlessBuff))
    {
        OrderRetreat();
    }
}

void AWW3Entity::TickMovement(float Dt)
{
    bIsCurrentlyMoving = false;
    if (bInDugout)
    {
        CurrentVel2D = FVector2D::ZeroVector;
        return;
    }

    UWorld* W = GetWorld();
    UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;
    UWW3PhysicsSubsystem* PhysSys = W ? W->GetSubsystem<UWW3PhysicsSubsystem>() : nullptr;
    const EWW3NavDomain NavDom = GetNavDomain();

    // 1. Resolve current strategic goal & waypoint progression (A* + String-Pulled Pathfinding!)
    FVector Goal = MoveTarget;
    bool bGo = false;
    const bool bTRDefendOrPassive = (GM && GM->MatchMode == EWW3MatchMode::TestRange && Team != 0 &&
        (GM->TestRangeAIMode == EWW3TestRangeAI::Passive || GM->TestRangeAIMode == EWW3TestRangeAI::DefendOnly));

    if (AWW3Entity* T = AttackTarget.Get())
    {
        if (!T->IsAlive()) { AttackTarget = nullptr; }
        else if (!bTRDefendOrPassive)
        {
            const float Dist = FVector::Dist2D(T->GetActorLocation(), GetActorLocation());
            if (Dist > RangeUU() * 0.88f + T->GetSelectRadius())
            {
                Goal = T->GetActorLocation();
                bGo = true;
                PathReplanTimer -= Dt;
                if (PathWaypoints.IsEmpty() || PathReplanTimer <= 0.f)
                {
                    RequestPathTo(Goal, false);
                }
            }
        }
    }
    if (!bGo && bHasMove)
    {
        if (bAttackMove && AttackTarget.IsValid()) { bGo = false; }
        else
        {
            Goal = MoveTarget;
            bGo = true;
            if (PathWaypoints.IsEmpty() && PathSys && PathSys->IsGridBuilt() && NavDom != EWW3NavDomain::Aircraft)
            {
                RequestPathTo(Goal, Def.Cls == TEXT("harv") || Def.Cls == TEXT("dozer"));
            }
        }
    }

    // Advance along A* string-pulled waypoints cleanly
    FVector ActiveWaypoint = Goal;
    if (bGo && PathWaypoints.Num() > 0)
    {
        while (PathWaypointIdx < PathWaypoints.Num())
        {
            const float ArriveR = (PathWaypointIdx == PathWaypoints.Num() - 1) ? 75.f : 230.f;
            if (FVector::DistSquared2D(GetActorLocation(), PathWaypoints[PathWaypointIdx]) <= FMath::Square(ArriveR))
            {
                ++PathWaypointIdx;
            }
            else
            {
                break;
            }
        }
        if (PathWaypointIdx < PathWaypoints.Num())
        {
            ActiveWaypoint = PathWaypoints[PathWaypointIdx];
        }
        else
        {
            if (bHasMove && !AttackTarget.IsValid()) bHasMove = false;
            bGo = false;
            PathWaypoints.Reset();
            PathWaypointIdx = 0;
        }
    }

    // 2. Gather local neighbor states for Predictive RVO Velocity-Obstacle Steering & Hard Non-Penetration
    const FVector MyLoc = GetActorLocation();
    TArray<FWW3NavAgentState> Neighbors;
    if (GM)
    {
        const float GatherR = FMath::Max(1600.f, VisualRadius * 5.2f);
        const float GatherR2 = GatherR * GatherR;
        for (AWW3Entity* Other : GM->Entities)
        {
            if (!Other || Other == this || !Other->IsAlive()) continue;
            if ((Def.Category == EWW3Category::Aircraft) != (Other->Def.Category == EWW3Category::Aircraft)) continue;
            const FVector OLoc = Other->GetActorLocation();
            if (FVector::DistSquared2D(MyLoc, OLoc) > GatherR2) continue;
            FWW3NavAgentState NS;
            NS.Pos         = FVector2D(OLoc.X, OLoc.Y);
            NS.Vel         = Other->GetVelocity2D();
            NS.RadiusUU    = Other->VisualRadius * (Other->IsBuilding() ? 0.96f : 0.88f);
            NS.MassTons    = Other->GetMassTons();
            NS.TeamId      = Other->Team;
            NS.bIsBuilding = Other->IsBuilding();
            NS.bIsMoving   = Other->IsMoving();
            Neighbors.Add(NS);
        }
    }

    const EWW3SuppressionState SupSt = GetSuppressionState();
    const bool bPinned = (SupSt == EWW3SuppressionState::Pinned && !IsRouting());

    const float WeatherK = (Def.Category == EWW3Category::Aircraft) ? FMath::Max(0.35f, GM->CurrentWeather.Air) : GM->CurrentWeather.Spd;
    const float SupSpeedK = IsRouting() ? 1.32f : UWW3CombatSubsystem::GetSuppressionSpeedMultiplier(SupSt);
    const FWW3TeamState* TS = GM ? GM->GetTeamConst(Team) : nullptr;
    float DoctrineSpdK = 1.f;
    if (TS && TS->ActivePosture == EWW3StrategicPosture::Blitz) DoctrineSpdK *= 1.15f;
    if (Stance == EWW3TacticalStance::PullBack) DoctrineSpdK *= 1.25f;
    if (const FWW3FactionDef* FacD = GM ? GM->GetFaction(FactionKey) : nullptr; FacD && TS && !TS->bCommanderLost)
    {
        DoctrineSpdK *= (1.f + FacD->Commander.SpeedBonus);
    }
    const float TerrainSpdK = (PathSys && PathSys->IsGridBuilt()) ? PathSys->GetTerrainSpeedMultiplier(MyLoc, NavDom) : 1.0f;
    const float MaxSpeed = (bPinned || Def.Speed <= 0.f) ? 0.f : (Def.Speed * (GM ? GM->UUPerSimPx : 10.f) * WeatherK * SupSpeedK * DoctrineSpdK * TerrainSpdK);

    // 3. Preferred velocity vector + Jets continuous aerodynamic loiter orbit (jets never hover stationary!)
    FVector2D PrefVel = FVector2D::ZeroVector;
    const bool bIsJet = (Def.Category == EWW3Category::Aircraft && !RotorPivot);
    if (bGo && MaxSpeed > 1.f)
    {
        FVector2D ToWP(ActiveWaypoint.X - MyLoc.X, ActiveWaypoint.Y - MyLoc.Y);
        const float D = ToWP.Size();
        if (D < 48.f && PathWaypoints.Num() <= 1)
        {
            if (bHasMove && !AttackTarget.IsValid()) bHasMove = false;
            bGo = false;
        }
        else if (D > 1.f)
        {
            // Smooth arrival deceleration on final waypoint
            const float SlowFactor = (PathWaypointIdx >= PathWaypoints.Num() - 1 && D < 320.f) ? FMath::Clamp(D / 320.f, 0.25f, 1.f) : 1.f;
            PrefVel = (ToWP / D) * (MaxSpeed * SlowFactor);
        }
    }
    else if (bIsJet && MaxSpeed > 1.f)
    {
        // Authentic jet aerodynamic loiter orbit around current patrol anchor (never freezes mid-air!)
        const FVector Fwd = GetActorForwardVector().GetSafeNormal2D();
        const FVector Right = GetActorRightVector().GetSafeNormal2D();
        const FVector OrbitDir = (Fwd * 0.92f + Right * 0.39f).GetSafeNormal2D();
        PrefVel = FVector2D(OrbitDir.X, OrbitDir.Y) * (MaxSpeed * 0.72f);
        bGo = true;
    }

    // 4. Predictive RVO Steering + Mass-Weighted Hard Non-Penetration
    FWW3NavAgentState SelfState;
    SelfState.Pos         = FVector2D(MyLoc.X, MyLoc.Y);
    SelfState.Vel         = CurrentVel2D;
    SelfState.RadiusUU    = VisualRadius * 0.88f;
    SelfState.MassTons    = VehiclePhys.MassTons;
    SelfState.TeamId      = Team;
    SelfState.bIsBuilding = false;
    SelfState.bIsMoving   = bGo;

    FVector2D HardPush = FVector2D::ZeroVector;
    FVector2D SteeredVel = PrefVel;
    if (PathSys)
    {
        SteeredVel = PathSys->ComputeIntelligentSteering(SelfState, PrefVel, FMath::Max(MaxSpeed, 120.f), NavDom, Neighbors, HardPush);
    }

    // 5. Hyper-Realistic Vehicle Inertia, Acceleration/Braking, Traction & Turning Dynamics!
    const float ClampedDt = FMath::Clamp(Dt, 0.001f, 0.05f);
    if (Def.Category == EWW3Category::Vehicle)
    {
        const FVector2D DeltaV = SteeredVel - CurrentVel2D;
        const float DeltaMag = DeltaV.Size();
        const bool bBraking = (SteeredVel.SizeSquared() < CurrentVel2D.SizeSquared());
        const float MaxDV = (bBraking ? VehiclePhys.MaxBrakeUU : VehiclePhys.MaxAccelUU) * ClampedDt;
        if (DeltaMag > MaxDV && DeltaMag > 1e-3f)
        {
            CurrentVel2D += (DeltaV / DeltaMag) * MaxDV;
        }
        else
        {
            CurrentVel2D = SteeredVel;
        }
        // Slope grade resistance: heavy vehicles slow climbing steep hills, accelerate slightly downhill
        const float SlopeGradeMult = FMath::Clamp(1.f - Suspension.TargetPitch * 0.016f, 0.65f, 1.15f);
        CurrentVel2D = CurrentVel2D.GetClampedToMaxSize(FMath::Max(MaxSpeed * SlopeGradeMult, 120.f));
    }
    else
    {
        // Responsive infantry & aerodynamic aircraft momentum interpolation
        const float InterpRate = (Def.Category == EWW3Category::Infantry) ? 14.f : 3.2f;
        CurrentVel2D = FMath::Vector2DInterpTo(CurrentVel2D, SteeredVel, ClampedDt, InterpRate);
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

    // 7. 4-Point Raycast Ground Suspension Solver (vehicles) / Ground Conformance (infantry) / Altitude (aircraft)
    if (Def.Category == EWW3Category::Vehicle && PhysSys)
    {
        GroundTraceTimer -= Dt;
        if (GroundTraceTimer <= 0.f)
        {
            GroundTraceTimer = 0.05f;
            float AvgZ = BaseZ, SPitch = 0.f, SRoll = 0.f;
            if (PhysSys->Sample4PointTerrainPlane(Loc, GetActorForwardVector(), GetActorRightVector(),
                VehiclePhys.HalfLengthUU, VehiclePhys.HalfWidthUU, this, AvgZ, SPitch, SRoll))
            {
                Suspension.GroundZ     = bOnBridge ? FMath::Max(AvgZ, Loc.Z) : AvgZ;
                Suspension.TargetPitch = SPitch;
                Suspension.TargetRoll  = SRoll;
            }
        }
        BaseZ = FMath::FInterpTo(BaseZ, Suspension.GroundZ, ClampedDt, 14.f);
        Loc.Z = BaseZ;

        const FVector2D Fwd2D(GetActorForwardVector().X, GetActorForwardVector().Y);
        const float CurFwdSpeed = FVector2D::DotProduct(CurrentVel2D, Fwd2D.GetSafeNormal());
        const float FwdAccel = (CurFwdSpeed - LastForwardSpeed) / ClampedDt;
        LastForwardSpeed = CurFwdSpeed;

        const float CurYaw = GetActorRotation().Yaw;
        const float YawRate = FRotator::NormalizeAxis(CurYaw - LastYawDeg) / ClampedDt;
        LastYawDeg = CurYaw;

        UWW3PhysicsSubsystem::StepSuspension(Suspension, VehiclePhys, FwdAccel, YawRate, CurrentVel2D.Size(), ClampedDt);
    }
    else if (Def.Category != EWW3Category::Aircraft)
    {
        GroundTraceTimer -= Dt;
        if (GroundTraceTimer <= 0.f && W)
        {
            GroundTraceTimer = 0.08f;
            FHitResult GHit;
            FCollisionQueryParams GQ(SCENE_QUERY_STAT(WW3MoveGround), false);
            GQ.AddIgnoredActor(this);
            if (W->LineTraceSingleByObjectType(GHit, FVector(Loc.X, Loc.Y, 4500.f), FVector(Loc.X, Loc.Y, -2000.f), FCollisionObjectQueryParams(ECC_WorldStatic), GQ))
            {
                BaseZ = FMath::FInterpTo(BaseZ, bOnBridge ? FMath::Max((float)GHit.ImpactPoint.Z, Loc.Z) : (float)GHit.ImpactPoint.Z, ClampedDt, 14.f);
            }
        }
        Loc.Z = BaseZ;
    }
    else
    {
        Loc.Z = BaseZ + FMath::Sin(W->TimeSeconds * 1.8f + Team) * (bIsJet ? 18.f : 26.f);
    }

    SetActorLocation(Loc);

    // 8. Heading Rotation + Aircraft Aerodynamic Banking + Automatic Stuck-Recovery Re-routing!
    const float SpeedNow = CurrentVel2D.Size();
    if (SpeedNow > 18.f)
    {
        bIsCurrentlyMoving = true;
        const FRotator CurRot = GetActorRotation();
        const float WantYaw = FMath::RadiansToDegrees(FMath::Atan2(CurrentVel2D.Y, CurrentVel2D.X));
        const float YawDiff = FRotator::NormalizeAxis(WantYaw - CurRot.Yaw);
        if (Def.Category == EWW3Category::Aircraft)
        {
            BankAngle = FMath::FInterpTo(BankAngle, FMath::Clamp(YawDiff * 0.55f, -34.f, 34.f), ClampedDt, 4.5f);
        }
        const float TurnRate = (Def.Category == EWW3Category::Infantry) ? 520.f
            : (Def.Category == EWW3Category::Vehicle ? VehiclePhys.TurnRateDegSec * 1.45f : (bIsJet ? 95.f : 155.f));
        SetActorRotation(FMath::RInterpConstantTo(CurRot, FRotator(0.f, WantYaw, 0.f), ClampedDt, TurnRate));
    }

    // Automatic stuck detector: if ordered to move but blocked for 1.6s, replan cleanly around congestion!
    if (bGo && !bPinned && NavDom != EWW3NavDomain::Aircraft)
    {
        StuckAccum += ClampedDt;
        if (StuckAccum >= 1.6f)
        {
            if (FVector::DistSquared2D(Loc, StuckCheckPos) < FMath::Square(45.f))
            {
                RequestPathTo(Goal, false);
            }
            StuckCheckPos = Loc;
            StuckAccum = 0.f;
        }
    }
    else
    {
        StuckAccum = 0.f;
        StuckCheckPos = Loc;
    }
}

AWW3Entity* AWW3Entity::FindTarget() const
{
    const float Range = RangeUU() * FMath::Max(0.5f, GM->CurrentWeather.Vis);
    const float ScanR = FMath::Max(Range, 1950.f);
    AWW3Entity* Best = nullptr;
    float BestScore = TNumericLimits<float>::Max();
    const FVector Me = GetActorLocation();
    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive() || !GM->AreEnemies(Team, E->Team)) continue;
        if (E->IsCloaked() && FVector::DistSquared2D(Me, E->GetActorLocation()) > FMath::Square(850.f)) continue;
        if (E->Def.Category == EWW3Category::Aircraft && Def.Weapon.AntiAir <= 0) continue;
        if (E->Def.Category != EWW3Category::Aircraft && Def.Weapon.AntiAir >= 2) continue;
        const float D = FVector::Dist2D(Me, E->GetActorLocation()) - E->GetSelectRadius();
        if (D > ScanR) continue;
        const float Score = D + (E->IsBuilding() ? 750.f : 0.f);
        if (Score < BestScore) { BestScore = Score; Best = E; }
    }
    return Best;
}

void AWW3Entity::TickCombat(float Dt)
{
    if (Def.Weapon.Damage <= 0.f || Def.bNoAttack) return;
    // ww3rts.pages.dev Test Range Passive rule: enemy targets stand still and do NOT fire back!
    if (GM && GM->MatchMode == EWW3MatchMode::TestRange && Team != 0 && GM->TestRangeAIMode == EWW3TestRangeAI::Passive)
    {
        AttackTarget = nullptr;
        return;
    }
    Cooldown -= Dt;
    if (IsRouting() || IsOutOfAmmo()) return;

    ScanTimer -= Dt;
    AWW3Entity* T = AttackTarget.Get();
    if (T && !T->IsAlive()) { AttackTarget = nullptr; T = nullptr; }

    if (!T && ScanTimer <= 0.f)
    {
        ScanTimer = 0.30f;
        AWW3Entity* Found = FindTarget();
        if (Found && (IsBuilding() || !bHasMove || bAttackMove || bInDugout))
        {
            const float D = FVector::Dist2D(Found->GetActorLocation(), GetActorLocation()) - Found->GetSelectRadius();
            if (D <= RangeUU() || (!IsBuilding() && !bInDugout)) { AttackTarget = Found; T = Found; }
        }
        else if (Found && bHasMove)
        {
            const float D = FVector::Dist2D(Found->GetActorLocation(), GetActorLocation()) - Found->GetSelectRadius();
            if (D <= RangeUU() && Cooldown <= 0.f) FireAt(Found);
        }
    }
    if (!T) return;

    const float D = FVector::Dist2D(T->GetActorLocation(), GetActorLocation()) - T->GetSelectRadius();
    if (D > RangeUU())
    {
        if (IsBuilding() || bInDugout) AttackTarget = nullptr;
        return;
    }

    if (!IsBuilding())
    {
        const FVector Dir = (T->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
        SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, Dir.Rotation().Yaw, 0.f), Dt, 540.f));
    }
    if (Cooldown <= 0.f) FireAt(T);
}

void AWW3Entity::FireAt(AWW3Entity* T)
{
    if (!T || !GM) return;
    UWorld* W = GetWorld();

    if (GM->MatchMode != EWW3MatchMode::TestRange && !GM->bGodInfAmmo && MaxAmmo > 0.f)
    {
        Ammo = FMath::Max(0.f, Ammo - 1.f);
    }

    const FWW3FactionDef* F = GM->GetFaction(FactionKey);
    const FWW3TeamState* TeamSt = GM->GetTeamConst(Team);
    float UpgDmg = TeamSt ? TeamSt->UpgradeDamageMult : 1.f;
    if (TeamSt)
    {
        if (TeamSt->bTechTotalWar && Def.Category == EWW3Category::Infantry) UpgDmg *= 1.20f;
        if (TeamSt->ActivePosture == EWW3StrategicPosture::Blitz) UpgDmg *= 1.10f;
        if (TeamSt->PermanentPlan == EWW3BattlePlan::DeepStrikeDoctrine && (Def.Category == EWW3Category::Aircraft || Def.Cls == TEXT("arty"))) UpgDmg *= 1.18f;
        if (!TeamSt->bCommanderLost && F) UpgDmg *= (1.f + F->Commander.DmgBonus);
    }
    if (RoofTurret == EWW3RoofTurret::Bunker) UpgDmg *= 1.25f;
    if (Stance == EWW3TacticalStance::Ambush && bAmbushFirstShotReady)
    {
        UpgDmg *= 1.22f;
        bAmbushFirstShotReady = false;
        GM->PushFloatingCombatText(TEXT("AMBUSH +22%!"), T->GetActorLocation() + FVector(0, 0, T->VisualHeight + 80.f), FLinearColor(0.98f, 0.86f, 0.24f, 1.f), 1.5f);
    }
    const float VetDmg = 1.f + VetRank * 0.10f;

    // High Ground elevation advantage (+15% downhill, -10% uphill)
    const float Dz = GetActorLocation().Z - T->GetActorLocation().Z;
    float ElevMult = 1.f;
    if (Def.Category != EWW3Category::Aircraft && T->Def.Category != EWW3Category::Aircraft)
    {
        if (Dz > 120.f) ElevMult = 1.15f;
        else if (Dz < -120.f) ElevMult = 0.90f;
    }

    const float FireRateK = UWW3CombatSubsystem::GetSuppressionFireRateMultiplier(GetSuppressionState());
    Cooldown = FMath::Max(0.15f, Def.Weapon.CooldownSec) / FMath::Max(0.25f, FireRateK);
    RecoilAlpha = 1.f;
    // Inject physical cannon recoil pitch & downward suspension squat impulse into vehicle chassis!
    if (Def.Category == EWW3Category::Vehicle)
    {
        Suspension.PitchVel += VehiclePhys.CannonRecoilPitch * 8.2f;
        Suspension.HeaveVel -= 26.f;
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
        const int32 Fallen = MorSub->CountRecentFriendlyCasualtiesNear(Team, GetActorLocation());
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

    const FVector FwdDir = GetActorForwardVector().GetSafeNormal2D();
    FVector Muzzle = GetActorLocation() + FwdDir * (VisualRadius * 0.78f) + FVector(0.f, 0.f, VisualHeight * 0.54f);
    if (Def.Category == EWW3Category::Infantry && SquadPivots.Num() > 0)
    {
        const int32 ShooterIdx = FMath::FloorToInt(ShotCounter) % FMath::Max(1, GetAliveSquadMembers());
        if (SquadPivots.IsValidIndex(ShooterIdx) && SquadPivots[ShooterIdx])
        {
            Muzzle = SquadPivots[ShooterIdx]->GetComponentLocation() + FwdDir * 35.f + FVector(0.f, 0.f, 92.f);
        }
    }

    // Lead moving targets slightly for intelligent ballistic aiming!
    const FVector2D TargetVel2D = T->GetVelocity2D();
    const float EstDist = FVector::Dist2D(Muzzle, T->GetActorLocation());
    const float LeadSec = FMath::Clamp(EstDist / 8500.f, 0.f, 0.45f);
    const FVector HitLoc = T->GetActorLocation() + FVector(TargetVel2D.X * LeadSec + FMath::FRandRange(-45.f, 45.f), TargetVel2D.Y * LeadSec + FMath::FRandRange(-45.f, 45.f), 55.f);
    const bool bHeavy = (Def.Category != EWW3Category::Infantry) || (Def.Weapon.Splash > 15.f);
    const FName WepType = Def.Weapon.Type;
    const float SplashSim = Def.Weapon.Splash;
    const int32 MyTeam = Team;
    TWeakObjectPtr<AWW3Entity> WeakSelf(this);
    TWeakObjectPtr<AWW3Entity> WeakTarget(T);
    TWeakObjectPtr<AWW3GameMode> WeakGM(GM);

    // Muzzle flash burst + cannon blast dust cloud + firing audio immediately at shot
    GM->SpawnImpactFX(Muzzle, bHeavy ? 115.f : 42.f, FLinearColor(1.f, 0.84f, 0.34f), bHeavy ? 0.22f : 0.14f);
    if (bHeavy)
    {
        GM->SpawnDustPuff(GetActorLocation() + FwdDir * (VisualRadius * 0.6f) + FVector(0.f, 0.f, 16.f), 110.f, 0.85f);
    }
    if (W) LastFireTime = W->GetTimeSeconds();
    if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->ReportCombatEvent(bHeavy ? 0.10f : 0.04f);
        Aud->PlayWeaponSFX(WepType, GetActorLocation(), bHeavy ? 0.72f : 0.42f);
    }

    // Launch TRUE Newtonian ballistic projectile: damage, armor ricochet & explosive blast impulse trigger on PHYSICAL IMPACT!
    GM->SpawnBallisticProjectile(Muzzle, HitLoc, WepType, SplashSim >= 22.f,
        [WeakSelf, WeakTarget, WeakGM, Dmg, WepType, SplashSim, bHeavy, MyTeam](AWW3ProjectileActor* Proj, const FVector& ImpactPos, const FVector& ImpactDir, bool bHitTerrain)
        {
            AWW3GameMode* LocalGM = WeakGM.Get();
            if (!LocalGM) return;
            AWW3Entity* Att = WeakSelf.Get();
            AWW3Entity* Vic = WeakTarget.Get();

            if (Vic && Vic->IsAlive())
            {
                // Evaluate sloped armor terminal ballistics & glancing AP ricochet!
                const FWW3ArmorImpactResult ArmRes = UWW3PhysicsSubsystem::EvaluateArmorImpact(
                    ImpactDir, Vic->GetActorForwardVector(), Vic->GetActorRightVector(),
                    WepType, Vic->Def.Armor, !Vic->IsBuilding() && Vic->Def.Category == EWW3Category::Vehicle);

                if (ArmRes.bRicochet && Proj)
                {
                    Proj->DeflectRicochet(ImpactPos, ArmRes.ReflectDir);
                    LocalGM->SpawnImpactFX(ImpactPos, 110.f, FLinearColor(1.f, 0.92f, 0.45f), 0.35f);
                    LocalGM->PushFloatingCombatText(TEXT("RICOCHET!"), ImpactPos + FVector(0.f, 0.f, 110.f), FLinearColor(1.f, 0.90f, 0.32f, 1.f), 1.35f);
                    Vic->ApplyHit(Dmg * ArmRes.DamageMult, Att, WepType, ImpactDir);
                    return;
                }
                Vic->ApplyHit(Dmg, Att, WepType, ImpactDir);
            }

            // Physical explosion FX, scorch crater, blast shockwave impulse & splash damage on arrival!
            LocalGM->SpawnImpactFX(ImpactPos, bHeavy ? 190.f + SplashSim * 3.2f : 72.f, FLinearColor(1.f, 0.56f, 0.14f), bHeavy ? 0.90f : 0.36f);
            if (bHeavy && SplashSim >= 18.f)
            {
                LocalGM->SpawnScorchMark(FVector(ImpactPos.X, ImpactPos.Y, ImpactPos.Z + 5.f), 260.f + SplashSim * 4.f);
                LocalGM->ApplyExplosionShockwaveToNearby(ImpactPos, FMath::Max(420.f, SplashSim * LocalGM->UUPerSimPx * 1.4f), FMath::Clamp(Dmg * 0.25f, 8.f, 60.f));
                if (UWorld* LW = LocalGM->GetWorld())
                {
                    if (UWW3AudioSubsystem* LAud = LW->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        LAud->PlayExplosionSFX(ImpactPos, SplashSim >= 45.f, 0.62f);
                    }
                    if (UWW3AISubsystem* LAI = LW->GetSubsystem<UWW3AISubsystem>())
                    {
                        LAI->StampCombatHeat(ImpactPos, 1.2f);
                    }
                }
            }

            if (SplashSim > 0.f)
            {
                const float R = SplashSim * LocalGM->UUPerSimPx;
                const float R2 = R * R;
                for (AWW3Entity* E : LocalGM->Entities)
                {
                    if (E && E != Vic && E->IsAlive() && LocalGM->AreEnemies(MyTeam, E->Team) && FVector::DistSquared2D(E->GetActorLocation(), ImpactPos) < R2)
                    {
                        E->ApplyHit(Dmg * 0.45f, Att, WepType, (E->GetActorLocation() - ImpactPos).GetSafeNormal());
                    }
                }
                for (AWW3CoverPropActor* Prop : LocalGM->CoverProps)
                {
                    if (IsValid(Prop) && FVector::DistSquared2D(Prop->GetActorLocation(), ImpactPos) < R2)
                    {
                        Prop->ApplyExplosiveDamage(Dmg * 0.4f);
                    }
                }
            }
        });
}

void AWW3Entity::ApplyHit(float Damage, AWW3Entity* Attacker, FName WeaponType, const FVector& ImpactDir)
{
    if (!IsAlive() || Damage <= 0.f) return;
    if (GM && GM->MatchMode == EWW3MatchMode::TestRange && GM->bGodInvincible && Team == 0) return;

    // Mountain Fortress rule: immune to ALL weapons except Bunker Buster (2 hits destroy it!)
    if (Def.bMountainFortress)
    {
        if (WeaponType != TEXT("bb"))
        {
            if (GM && FMath::FRand() < 0.25f)
            {
                GM->PushFloatingCombatText(TEXT("IMMUNE (NEED BUNKER BUSTER)"), GetActorLocation() + FVector(0, 0, VisualHeight + 60.f), FLinearColor(0.98f, 0.78f, 0.28f, 1.f), 1.5f);
            }
            return;
        }
        Health -= MaxHealth * 0.55f;
        if (Health <= 0.f) Die(Attacker);
        return;
    }

    // Mobile Iron Dome active interception of incoming rockets/missiles/artillery!
    if (GM && Attacker && (WeaponType == TEXT("arty") || WeaponType == TEXT("rocket") || WeaponType == TEXT("missile") || WeaponType == TEXT("boom")))
    {
        if (GM->TryIronDomeIntercept(Attacker->Team, GetActorLocation(), WeaponType))
        {
            return;
        }
    }

    UWorld* W = GetWorld();
    EWW3CoverLevel EffectiveCover = CurrentCover;
    if (Def.Category == EWW3Category::Infantry && Attacker && W)
    {
        if (UWW3CombatSubsystem* Combat = W->GetSubsystem<UWW3CombatSubsystem>())
        {
            EffectiveCover = Combat->EvaluateCoverAt(GetActorLocation(), Attacker->GetActorLocation(), bInDugout, bInGarrison);
            CurrentCover = EffectiveCover;
        }
    }

    float FinalDamage = Damage;
    if (Def.Category == EWW3Category::Infantry)
    {
        FinalDamage *= UWW3CombatSubsystem::GetCoverDamageMultiplier(EffectiveCover, WeaponType);
    }

    // Directional Armor (+20% Flank, +60% Rear) + Armored Stance (-14% Front) + Tank Kits (Dozer -15% Front, Slat -25% AT/drone)
    if (!IsBuilding() && Def.Category == EWW3Category::Vehicle && Attacker)
    {
        const FVector ToAttacker = (Attacker->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
        const float Dot = FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToAttacker);
        if (Dot < -0.45f)
        {
            FinalDamage *= 1.60f;
            if (GM && FMath::FRand() < 0.35f)
            {
                GM->PushFloatingCombatText(TEXT("REAR +60%!"), GetActorLocation() + FVector(0, 0, VisualHeight + 65.f), FLinearColor(1.f, 0.28f, 0.16f, 1.f), 1.4f);
            }
        }
        else if (Dot < 0.45f)
        {
            FinalDamage *= 1.20f;
            if (GM && FMath::FRand() < 0.28f)
            {
                GM->PushFloatingCombatText(TEXT("FLANK +20%"), GetActorLocation() + FVector(0, 0, VisualHeight + 55.f), FLinearColor(0.98f, 0.72f, 0.20f, 1.f), 1.3f);
            }
        }
        else
        {
            if (Stance == EWW3TacticalStance::Armored) FinalDamage *= 0.86f;
            if (VehicleKit == EWW3VehicleKit::DozerBlade) FinalDamage *= 0.85f;
        }

        if (VehicleKit == EWW3VehicleKit::SlatCage && (WeaponType == TEXT("at") || WeaponType == TEXT("rocket") || WeaponType == TEXT("boom") || WeaponType == TEXT("missile")))
        {
            FinalDamage *= 0.75f;
        }
    }

    // Smoke cloud cover (-45% dmg) + Hold The Line posture (-18% dmg) + EW Revetment vs missiles/drones (-30% dmg)
    if (GM)
    {
        if (!IsBuilding() && GM->IsLocationInSmoke(GetActorLocation())) FinalDamage *= 0.55f;
        if (const FWW3TeamState* MyT = GM->GetTeamConst(Team); MyT && MyT->ActivePosture == EWW3StrategicPosture::HoldTheLine) FinalDamage *= 0.82f;
        if (GM->IsNearFriendlyRevetment(Team, EWW3RevetmentKind::ElectronicWarfare, GetActorLocation()) &&
            (WeaponType == TEXT("missile") || WeaponType == TEXT("boom") || WeaponType == TEXT("arty")))
        {
            FinalDamage *= 0.70f;
        }
    }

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
        const float CoverSupK = bInf ? UWW3CombatSubsystem::GetCoverSuppressionMultiplier(EffectiveCover) : 0.25f;
        const float SupImp = UWW3CombatSubsystem::GetWeaponSuppressionImpulse(WeaponType, FinalDamage);
        Suppression = FMath::Min(1.f, Suppression + (SupImp + Frac * (bInf ? 1.4f : 0.35f)) * CoverSupK);

        const float Courage = F ? FMath::Max(0.3f, F->Morale.Courage) : 1.f;
        Morale = FMath::Max(0.f, Morale - Frac * 40.f / Courage);
        if (Attacker && !AttackTarget.IsValid() && IsCombatUnit() && !bHasMove) AttackTarget = Attacker;
    }

    if (Health <= 0.f) Die(Attacker);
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

void AWW3Entity::Die(AWW3Entity* Killer)
{
    if (bDead) return;
    bDead = true;
    Health = 0.f;
    SetSelected(false);

    if (Killer && Killer->IsAlive())
    {
        Killer->AwardKill();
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
                Aud->PlayExplosionSFX(GetActorLocation(), IsBuilding() || Def.HP >= 500.f, 0.90f);
            }
            if (Team == 0)
            {
                Aud->PlayFactionVO(FactionKey, Def.Category == EWW3Category::Infantry ? TEXT("manDown") : TEXT("lost"), 0.80f);
            }
        }
    }

    if (GM)
    {
        GM->SpawnImpactFX(GetActorLocation() + FVector(0, 0, VisualHeight * 0.42f), VisualRadius * 2.8f, FLinearColor(1.f, 0.38f, 0.06f), 1.55f);
        if (Def.Category != EWW3Category::Infantry)
        {
            GM->SpawnScorchMark(FVector(GetActorLocation().X, GetActorLocation().Y, GetActorLocation().Z + 5.2f), VisualRadius * 2.4f);
            GM->TriggerCameraShake(GetActorLocation(), IsBuilding() ? 1.0f : 0.55f);
            GM->ApplyExplosionShockwaveToNearby(GetActorLocation(), VisualRadius * 3.8f, IsBuilding() ? 48.f : 22.f);
            // Spawn real Chaos rigid-body charred hulk + flying explosive armor/debris chunks!
            if (Body && Body->GetStaticMesh())
            {
                GM->SpawnPhysicsWreckAndDebris(Body->GetStaticMesh(), GetActorLocation(), GetActorRotation(), Body->GetComponentScale(), VisualRadius, IsBuilding());
            }
        }
        if (bRegisteredNavObstacle && GetWorld())
        {
            if (UWW3PathfindingSubsystem* PathSys = GetWorld()->GetSubsystem<UWW3PathfindingSubsystem>())
            {
                PathSys->SetBuildingObstacle(GetActorLocation(), VisualRadius * 0.92f, false);
                bRegisteredNavObstacle = false;
            }
        }
        GM->OnEntityDied(this, Killer);
    }

    SetActorEnableCollision(false);
    SetActorHiddenInGame(true);
    SetLifeSpan(0.1f);
}
