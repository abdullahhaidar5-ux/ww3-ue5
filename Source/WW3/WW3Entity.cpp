#include "WW3Entity.h"
#include "WW3.h"
#include "WW3GameMode.h"
#include "WW3CombatSubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3MoraleSubsystem.h"
#include "WW3AudioSubsystem.h"
#include "WW3AISubsystem.h"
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

    BaseZ = GetActorLocation().Z;
    if (Def.Category == EWW3Category::Aircraft)
    {
        BaseZ = 940.f;
        SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, BaseZ));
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
            FString SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/tank/StaticMeshes/tank");
            if (Def.Category == EWW3Category::Infantry)      SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/sol_m_pose/sol_m_pose/StaticMeshes/sol_m_pose");
            else if (Def.Category == EWW3Category::Building) SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/b_barr/StaticMeshes/b_barr");
            else if (Def.Category == EWW3Category::Aircraft) SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/jet/StaticMeshes/jet");
            else if (Def.Category == EWW3Category::Naval)    SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/boat/StaticMeshes/boat");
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
                // Apply subtle faction tactical stripe / shoulder-patch mask on M_WW3_MasterPBR (friend vs. foe readability!)
                const FLinearColor TacticalFacCol = FLinearColor(
                    FMath::Clamp(Faction.Color.R * 0.55f, 0.04f, 0.42f),
                    FMath::Clamp(Faction.Color.G * 0.55f, 0.04f, 0.42f),
                    FMath::Clamp(Faction.Color.B * 0.55f, 0.04f, 0.42f),
                    1.f);
                const float TintStr = (Def.Category == EWW3Category::Building) ? 0.24f : (Def.bLeader ? 0.44f : 0.36f);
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
        // CoH3 Heavy Armor Hull Recoil + Engine Vibration + Slope Conformance + Diesel Exhaust + Track Dust!
        AnimPhase += Dt * (bIsCurrentlyMoving ? 14.5f : 5.2f);
        const float EngineHumZ = bIsCurrentlyMoving ? FMath::Sin(AnimPhase) * 2.6f : FMath::Sin(AnimPhase) * 0.7f;
        const float RecoilPitch = RecoilAlpha * 4.8f;
        const float RecoilSlide = -RecoilAlpha * 28.f;
        ModelPivot->SetRelativeLocation(FVector(RecoilSlide, 0.f, EngineHumZ));
        ModelPivot->SetRelativeRotation(FRotator(TerrainPitch + RecoilPitch, 0.f, TerrainRoll + (bIsCurrentlyMoving ? FMath::Sin(AnimPhase * 0.5f) * 0.9f : 0.f)));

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
                DustTimer = FMath::FRandRange(0.20f, 0.38f);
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
        BankAngle = FMath::FInterpTo(BankAngle, 0.f, Dt, 3.2f);
        ModelPivot->SetRelativeRotation(FRotator(bIsCurrentlyMoving ? -6.f : 0.f, 0.f, BankAngle));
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
    if (!bInAttackMove) AttackTarget = nullptr;
    BuildSite = nullptr;
}

void AWW3Entity::OrderAttack(AWW3Entity* Target)
{
    if (IsBuilding() || !IsCombatUnit() || !Target) return;
    AttackTarget = Target;
    bHasMove = false;
    BuildSite = nullptr;
}

void AWW3Entity::OrderStop()
{
    bHasMove = false;
    AttackTarget = nullptr;
    BuildSite = nullptr;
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
    }
}

void AWW3Entity::OrderBuild(AWW3Entity* Site)
{
    BuildSite = Site;
    if (Site)
    {
        const FVector Dir = (GetActorLocation() - Site->GetActorLocation()).GetSafeNormal2D();
        MoveTarget = Site->GetActorLocation() + (Dir.IsNearlyZero() ? FVector(1.f, 0.f, 0.f) : Dir) * (Site->GetSelectRadius() + 160.f);
        MoveTarget.Z = BaseZ;
        bHasMove = true;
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
            UStaticMesh* SB = GM->ResolveMesh(TEXT("/Game/ImportedFromBrowser/Models/sandbag/StaticMeshes/sandbag"), NAME_None);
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

    UpdateSquadAndPostureVisuals(Dt);

    if (IsBuilding())
    {
        if (!bConstructed) { TickConstruction(Dt); return; }
        TickProduction(Dt);
        if (Def.Weapon.Damage > 0.f) TickCombat(Dt);
        return;
    }

    // Clear finished build site reference cleanly so Dozer returns to idle
    if (BuildSite.IsValid() && (!BuildSite->IsAlive() || BuildSite->bConstructed))
    {
        BuildSite = nullptr;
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

    const float Rate = (1.f / FMath::Max(1.f, Def.BuildTimeSec)) * (bDozerNear ? 1.85f : 0.45f);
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
    const float Speed = (T && T->HasLowPower()) ? 0.5f : 1.f;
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
    if (bInDugout) return;

    FVector Goal;
    bool bGo = false;
    if (AWW3Entity* T = AttackTarget.Get())
    {
        if (!T->IsAlive()) { AttackTarget = nullptr; }
        else
        {
            const float Dist = FVector::Dist2D(T->GetActorLocation(), GetActorLocation());
            if (Dist > RangeUU() * 0.90f + T->GetSelectRadius()) { Goal = T->GetActorLocation(); bGo = true; }
        }
    }
    if (!bGo && bHasMove)
    {
        if (bAttackMove && AttackTarget.IsValid()) { bGo = false; }
        else { Goal = MoveTarget; bGo = true; }
    }

    // Soft unit-to-unit separation steering so armies never stack into overlapping blobs!
    FVector Separation = FVector::ZeroVector;
    if (Def.Category != EWW3Category::Aircraft && GM)
    {
        const FVector MyLoc = GetActorLocation();
        for (AWW3Entity* Other : GM->Entities)
        {
            if (!Other || Other == this || !Other->IsAlive() || Other->Def.Category == EWW3Category::Aircraft) continue;
            const float MinDist = (VisualRadius + Other->VisualRadius) * (Other->IsBuilding() ? 0.95f : 0.82f);
            const FVector Delta = MyLoc - Other->GetActorLocation();
            const float D2 = Delta.X * Delta.X + Delta.Y * Delta.Y;
            if (D2 > 1.f && D2 < MinDist * MinDist)
            {
                const float D = FMath::Sqrt(D2);
                const float Push = (MinDist - D) / MinDist;
                Separation += FVector(Delta.X / D, Delta.Y / D, 0.f) * Push;
            }
        }
    }

    if ((!bGo && Separation.SizeSquared2D() < 0.01f) || Def.Speed <= 0.f) return;

    const EWW3SuppressionState SupSt = GetSuppressionState();
    if (SupSt == EWW3SuppressionState::Pinned && !IsRouting()) return;

    const float WeatherK = Def.Category == EWW3Category::Aircraft ? FMath::Max(0.3f, GM->CurrentWeather.Air) : GM->CurrentWeather.Spd;
    const float SupSpeedK = IsRouting() ? 1.32f : UWW3CombatSubsystem::GetSuppressionSpeedMultiplier(SupSt);
    const float Speed = Def.Speed * GM->UUPerSimPx * WeatherK * SupSpeedK;

    FVector Loc = GetActorLocation();
    FVector MoveVec = FVector::ZeroVector;
    float DistToGoal = 0.f;

    if (bGo)
    {
        FVector To = Goal - Loc; To.Z = 0.f;
        DistToGoal = To.Size();
        if (DistToGoal < 42.f)
        {
            if (bHasMove && !AttackTarget.IsValid()) bHasMove = false;
            bGo = false;
        }
        else
        {
            MoveVec = To / DistToGoal;
        }
    }

    FVector Combined = MoveVec + Separation * (bGo ? 0.55f : 0.85f);
    Combined.Z = 0.f;
    if (Combined.SizeSquared() < 0.0004f) return;

    const FVector Dir = Combined.GetSafeNormal();
    const float Step = bGo ? FMath::Min(DistToGoal, Speed * Dt) : FMath::Min(Speed * 0.45f * Dt, 95.f * Dt);
    Loc += Dir * Step;
    Loc.X = FMath::Clamp(Loc.X, -21000.f, 21000.f);
    Loc.Y = FMath::Clamp(Loc.Y, -15000.f, 15000.f);

    // Conform ground units smoothly to sculpted STRAITS OF THUNDER hills, slopes, and bridge decks!
    if (Def.Category != EWW3Category::Aircraft)
    {
        GroundTraceTimer -= Dt;
        if (GroundTraceTimer <= 0.f)
        {
            GroundTraceTimer = 0.08f;
            FHitResult GHit;
            FCollisionQueryParams GQ(SCENE_QUERY_STAT(WW3MoveGround), false);
            GQ.AddIgnoredActor(this);
            if (GetWorld()->LineTraceSingleByObjectType(GHit, FVector(Loc.X, Loc.Y, 4500.f), FVector(Loc.X, Loc.Y, -2000.f), FCollisionObjectQueryParams(ECC_WorldStatic), GQ))
            {
                BaseZ = FMath::FInterpTo(BaseZ, GHit.ImpactPoint.Z, Dt * 4.f, 12.f);
                if (Def.Category == EWW3Category::Vehicle)
                {
                    const FVector Fwd = GetActorForwardVector().GetSafeNormal2D();
                    const FVector Rgt = GetActorRightVector().GetSafeNormal2D();
                    const float WantPitch = FMath::Clamp(-FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(GHit.ImpactNormal, Fwd), -0.45f, 0.45f))), -18.f, 18.f);
                    const float WantRoll  = FMath::Clamp( FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(GHit.ImpactNormal, Rgt), -0.45f, 0.45f))), -16.f, 16.f);
                    TerrainPitch = FMath::FInterpTo(TerrainPitch, WantPitch, Dt, 6.f);
                    TerrainRoll  = FMath::FInterpTo(TerrainRoll, WantRoll, Dt, 6.f);
                }
            }
        }
        Loc.Z = BaseZ;
    }
    else
    {
        Loc.Z = BaseZ + FMath::Sin(GetWorld()->TimeSeconds * 1.8f + Team) * 34.f;
    }
    SetActorLocation(Loc);

    if (bGo)
    {
        bIsCurrentlyMoving = true;
        const FRotator CurRot = GetActorRotation();
        const FRotator Want(0.f, Dir.Rotation().Yaw, 0.f);
        const float YawDiff = FRotator::NormalizeAxis(Want.Yaw - CurRot.Yaw);
        if (Def.Category == EWW3Category::Aircraft)
        {
            BankAngle = FMath::FInterpTo(BankAngle, FMath::Clamp(YawDiff * 0.45f, -28.f, 28.f), Dt, 4.f);
        }
        SetActorRotation(FMath::RInterpConstantTo(CurRot, Want, Dt, Def.Category == EWW3Category::Infantry ? 480.f : 260.f));
        if (bHasMove && DistToGoal - Step < 42.f && !AttackTarget.IsValid()) bHasMove = false;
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

    if (GM->MatchMode != EWW3MatchMode::TestRange && MaxAmmo > 0.f)
    {
        Ammo = FMath::Max(0.f, Ammo - 1.f);
    }

    const FWW3FactionDef* F = GM->GetFaction(FactionKey);
    const FWW3TeamState* TeamSt = GM->GetTeamConst(Team);
    const float UpgDmg = TeamSt ? TeamSt->UpgradeDamageMult : 1.f;
    const float VetDmg = 1.f + VetRank * 0.10f;

    const float FireRateK = UWW3CombatSubsystem::GetSuppressionFireRateMultiplier(GetSuppressionState());
    Cooldown = FMath::Max(0.15f, Def.Weapon.CooldownSec) / FMath::Max(0.25f, FireRateK);
    RecoilAlpha = 1.f;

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
    const float Dmg = Def.Weapon.Damage * GM->DamageMultiplier(Def.Weapon.Type, ArmorClass) * (F ? F->DamageMod : 1.f) * UpgDmg * VetDmg * GM->CurrentWeather.Acc * MoraleDmgMult * CoverAttackBonus;

    T->ApplyHit(Dmg, this, Def.Weapon.Type);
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

    const FVector HitLoc = T->GetActorLocation() + FVector(FMath::FRandRange(-55.f, 55.f), FMath::FRandRange(-55.f, 55.f), 52.f);
    const bool bHeavy = (Def.Category != EWW3Category::Infantry) || (Def.Weapon.Splash > 15.f);

    if (bHeavy || FMath::Fmod(ShotCounter, 2.f) < 1.f)
    {
        // Muzzle flash burst + dust kickback under cannon barrel
        GM->SpawnImpactFX(Muzzle, bHeavy ? 115.f : 42.f, FLinearColor(1.f, 0.84f, 0.34f), bHeavy ? 0.22f : 0.14f);
        if (bHeavy)
        {
            GM->SpawnDustPuff(GetActorLocation() + FwdDir * (VisualRadius * 0.6f) + FVector(0.f, 0.f, 16.f), 110.f, 0.85f);
        }
        GM->SpawnProjectile(Muzzle, HitLoc, Def.Weapon.Type, Def.Weapon.Splash >= 25.f);
        GM->SpawnImpactFX(HitLoc, bHeavy ? 190.f + Def.Weapon.Splash * 3.2f : 72.f, FLinearColor(1.f, 0.56f, 0.14f), bHeavy ? 0.90f : 0.36f);
        if (bHeavy && Def.Weapon.Splash >= 22.f)
        {
            GM->SpawnScorchMark(FVector(HitLoc.X, HitLoc.Y, 5.2f), 260.f + Def.Weapon.Splash * 4.f);
        }

        if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->ReportCombatEvent(bHeavy ? 0.18f : 0.06f);
            Aud->PlayWeaponSFX(Def.Weapon.Type, GetActorLocation(), bHeavy ? 0.72f : 0.42f);
            if (bHeavy && Def.Weapon.Splash >= 20.f)
            {
                Aud->PlayExplosionSFX(HitLoc, Def.Weapon.Splash >= 45.f, 0.62f);
            }
        }
        if (UWW3AISubsystem* AI = W ? W->GetSubsystem<UWW3AISubsystem>() : nullptr)
        {
            AI->StampCombatHeat(HitLoc, bHeavy ? 1.2f : 0.4f);
        }
    }

    if (Def.Weapon.Splash > 0.f)
    {
        const float R = Def.Weapon.Splash * GM->UUPerSimPx;
        const float R2 = R * R;
        for (AWW3Entity* E : GM->Entities)
        {
            if (E && E != T && E->IsAlive() && GM->AreEnemies(Team, E->Team) && FVector::DistSquared2D(E->GetActorLocation(), T->GetActorLocation()) < R2)
            {
                E->ApplyHit(Dmg * 0.45f, this, Def.Weapon.Type);
            }
        }
        for (AWW3CoverPropActor* Prop : GM->CoverProps)
        {
            if (IsValid(Prop) && FVector::DistSquared2D(Prop->GetActorLocation(), T->GetActorLocation()) < R2)
            {
                Prop->ApplyExplosiveDamage(Dmg * 0.4f);
            }
        }
    }
}

void AWW3Entity::ApplyHit(float Damage, AWW3Entity* Attacker, FName WeaponType)
{
    if (!IsAlive() || Damage <= 0.f) return;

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

    const float CoverDmgK = (Def.Category == EWW3Category::Infantry)
        ? UWW3CombatSubsystem::GetCoverDamageMultiplier(EffectiveCover, WeaponType)
        : 1.f;
    const float FinalDamage = Damage * CoverDmgK;
    Health -= FinalDamage;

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
            GM->SpawnScorchMark(FVector(GetActorLocation().X, GetActorLocation().Y, 5.2f), VisualRadius * 2.4f);
            GM->TriggerCameraShake(GetActorLocation(), IsBuilding() ? 1.0f : 0.55f);
        }
        GM->OnEntityDied(this, Killer);
    }

    SetActorEnableCollision(false);
    SetActorHiddenInGame(true);
    SetLifeSpan(0.1f);
}
