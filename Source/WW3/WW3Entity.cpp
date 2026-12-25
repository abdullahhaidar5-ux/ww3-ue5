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

    Tags.Add(TEXT("WW3_Entity"));
}

void AWW3Entity::InitEntity(AWW3GameMode* InGM, int32 InTeam, const FWW3FactionDef& Faction, const FWW3EntityDef& InDef, bool bStartConstructed)
{
    GM = InGM;
    Team = InTeam;
    FactionKey = Faction.Key;
    Def = InDef;
    MaxHealth = FMath::Max(1.f, Def.HP * Faction.HPMod);
    Health = MaxHealth;
    Morale = 100.f;
    Suppression = 0.f;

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
        BaseZ = 920.f;
        SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, BaseZ));
    }
    if (!bConstructed)
    {
        ModelPivot->SetRelativeScale3D(FVector(1.f, 1.f, 0.15f));
    }
    ScanTimer = FMath::FRand() * 0.3f;
    CoverTimer = FMath::FRand() * 0.25f;
    SmokeTimer = FMath::FRandRange(0.4f, 1.2f);
}

void AWW3Entity::BuildVisuals(const FWW3FactionDef& Faction)
{
    // 0. Use rigged SkeletalMesh ONLY if MeshKey explicitly points to a SkeletalMesh (combat-posed StaticMesh sol_m_pose/sol_e_pose/sol_w_pose preferred!)
    USkeletalMesh* SkelMesh = nullptr;
    if (GM && Def.Category == EWW3Category::Infantry && Def.MeshKey.Contains(TEXT("SkeletalMeshes")))
    {
        USkeletalMesh* Cand = GM->ResolveSkeletalMesh(Def.MeshKey);
        if (Cand && Cand->GetBounds().BoxExtent.Z > 1.f) SkelMesh = Cand;
    }

    if (SkelMesh)
    {
        const FBoxSphereBounds SB = SkelMesh->GetBounds();
        const float HeightZ = FMath::Max<float>((float)SB.BoxExtent.Z * 2.f, 1.f);
        const float TargetH = Def.bLeader ? 260.f : 215.f;
        const float UniformScale = TargetH / HeightZ;
        const float BottomZ = ((float)SB.Origin.Z - (float)SB.BoxExtent.Z) * UniformScale;
        VisualRadius = Def.bLeader ? 95.f : 155.f;
        VisualHeight = TargetH + 30.f;

        UAnimSequence* SoldierAnim = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/ImportedFromBrowser/Models/soldier/SkeletalMeshes/soldier_Anim.soldier_Anim"), nullptr, LOAD_NoWarn | LOAD_Quiet);

        Body->SetVisibility(false);
        Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);

        const int32 NumSoldiers = Def.bLeader ? 1 : 4;
        const FVector SquadOffsets[4] = {
            FVector( 75.f,   0.f, 0.f),
            FVector(-32.f, -82.f, 0.f),
            FVector(-32.f,  82.f, 0.f),
            FVector(-92.f,  10.f, 0.f),
        };
        const float YawJitter[4] = { 0.f, -14.f, 16.f, 5.f };

        for (int32 s = 0; s < NumSoldiers; ++s)
        {
            USceneComponent* Piv = NewObject<USceneComponent>(this);
            Piv->SetupAttachment(ModelPivot);
            Piv->SetRelativeLocation(NumSoldiers == 1 ? FVector::ZeroVector : SquadOffsets[s]);
            Piv->SetRelativeRotation(FRotator(0.f, NumSoldiers == 1 ? 0.f : YawJitter[s], 0.f));
            Piv->RegisterComponent();
            SquadPivots.Add(Piv);

            USkeletalMeshComponent* SKC = NewObject<USkeletalMeshComponent>(this);
            SKC->SetupAttachment(Piv);
            SKC->SetSkeletalMesh(SkelMesh);
            SKC->SetRelativeLocation(FVector(-(float)SB.Origin.X * UniformScale, -(float)SB.Origin.Y * UniformScale, -BottomZ));
            SKC->SetRelativeScale3D(FVector(UniformScale));
            SKC->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
            SKC->CastShadow = true;
            SKC->SetCollisionEnabled(s == 0 ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
            if (s == 0)
            {
                SKC->SetCollisionObjectType(ECC_WorldDynamic);
                SKC->SetCollisionResponseToAllChannels(ECR_Ignore);
                SKC->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
            }
            SKC->RegisterComponent();
            if (SoldierAnim)
            {
                SKC->PlayAnimation(SoldierAnim, true);
            }
            SkelParts.Add(SKC);
        }

        // Crisp CoH3 selection ring (hidden unless unit is selected!)
        FactionRingColor = FLinearColor(0.22f, 1.0f, 0.40f, 0.92f);
        if (GM && GM->PlaneMesh)
        {
            SelectRing->SetStaticMesh(GM->PlaneMesh);
            SelectRing->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
            const float RingDim = (VisualRadius * 2.15f) / 100.f;
            SelectRing->SetRelativeScale3D(FVector(RingDim, RingDim, 1.f));
            if (UMaterialInterface* RingMat = GM->GetTacticalRingMaterial())
            {
                RingMID = UMaterialInstanceDynamic::Create(RingMat, this);
                RingMID->SetVectorParameterValue(TEXT("Color"), FactionRingColor);
                SelectRing->SetMaterial(0, RingMID);
            }
            SelectRing->SetVisibility(false);
        }
        return;
    }

    // 1. Gather ALL verified imported 3D StaticMeshes for this entity (supports full multi-part GLB assemblies!)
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
        // Guaranteed real 3D fallback (never engine Cube/Cylinder!)
        if (LoadedMeshes.Num() == 0)
        {
            FString SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/tank/StaticMeshes/tank");
            if (Def.Category == EWW3Category::Infantry)      SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/sol_m/StaticMeshes/sol_m");
            else if (Def.Category == EWW3Category::Building) SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/b_barr/StaticMeshes/b_barr");
            else if (Def.Category == EWW3Category::Aircraft) SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/jet/StaticMeshes/jet");
            else if (Def.Category == EWW3Category::Naval)    SafeMesh = TEXT("/Game/ImportedFromBrowser/Models/boat/StaticMeshes/boat");
            if (UStaticMesh* M = GM->ResolveMesh(SafeMesh, NAME_None)) LoadedMeshes.Add(M);
        }
    }

    // 2. Compute unified bounding box across ALL sub-meshes so multi-part models stay 100% intact & grounded!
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
            TargetDim = Def.bLeader ? 235.f : 195.f;
            bScaleByHeight = true;
            VisualRadius = Def.bLeader ? 85.f : 135.f; // Fireteam footprint
            VisualHeight = TargetDim + 30.f;
            break;
        case EWW3Category::Vehicle:
            TargetDim = FMath::Clamp(Def.Radius * 52.f, 480.f, 880.f);
            VisualRadius = TargetDim * 0.56f;
            VisualHeight = FMath::Clamp(TargetDim * 0.44f, 210.f, 380.f);
            break;
        case EWW3Category::Aircraft:
            TargetDim = FMath::Clamp(Def.Radius * 56.f, 560.f, 1200.f);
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
            TargetDim = FMath::Clamp(Def.Footprint * (GM ? GM->UUPerSimPx : 10.f), 640.f, 1520.f);
            VisualRadius = TargetDim * 0.56f;
            VisualHeight = FMath::Clamp(TargetDim * 0.58f, 380.f, 840.f);
            break;
    }

    const float UniformScale = TargetDim / (bScaleByHeight ? HeightZ : MaxHoriz);
    const float BottomZ = (float)CombinedBox.Min.Z * UniformScale;

    // Auto-align glTF vehicles/aircraft/ships whose long axis imported along Y to UE +X forward
    const bool bAlignYaw90 = (Def.Category == EWW3Category::Vehicle || Def.Category == EWW3Category::Aircraft || Def.Category == EWW3Category::Naval)
                          && (BoxSize.Y > BoxSize.X * 1.18f);
    const FRotator MeshRot = bAlignYaw90 ? FRotator(0.f, -90.f, 0.f) : FRotator::ZeroRotator;
    const FVector GroundOffset = MeshRot.RotateVector(FVector(-(float)BoxCenter.X * UniformScale, -(float)BoxCenter.Y * UniformScale, 0.f));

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
            // Preserve authentic imported PBR materials (ZERO solid flat color overwrites!)
            Comp->SetRelativeLocation(FVector(GroundOffset.X, GroundOffset.Y, -BottomZ));
            Comp->SetRelativeScale3D(FVector(UniformScale));
            Comp->SetRelativeRotation(MeshRot);
            Comp->SetVisibility(true);
        }
    };

    // 3. Infantry render as CoH3 4-Soldier Tactical Fireteams (Heroes render solo at commanding scale)
    if (Def.Category == EWW3Category::Infantry && !Def.bLeader && LoadedMeshes.Num() > 0)
    {
        const FVector SquadOffsets[4] = {
            FVector( 68.f,   0.f, 0.f),   // Pointman
            FVector(-28.f, -72.f, 0.f),   // Left rifleman
            FVector(-28.f,  72.f, 0.f),   // Right rifleman
            FVector(-82.f,   8.f, 0.f),   // Squad NCO / rear
        };
        const float YawJitter[4] = { 0.f, -12.f, 14.f, 4.f };

        for (int32 s = 0; s < 4; ++s)
        {
            USceneComponent* Piv = NewObject<USceneComponent>(this);
            Piv->SetupAttachment(ModelPivot);
            Piv->SetRelativeLocation(SquadOffsets[s]);
            Piv->SetRelativeRotation(FRotator(0.f, YawJitter[s], 0.f));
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

    // 4. Crisp CoH3 selection ring (hidden unless selected — zero glowing green halos on idle armor/squads!)
    FactionRingColor = FLinearColor(0.22f, 1.0f, 0.40f, 0.92f);
    if (GM && GM->PlaneMesh)
    {
        SelectRing->SetStaticMesh(GM->PlaneMesh);
        SelectRing->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
        const float RingDim = (VisualRadius * 2.15f) / 100.f;
        SelectRing->SetRelativeScale3D(FVector(RingDim, RingDim, 1.f));
        if (UMaterialInterface* RingMat = GM->GetTacticalRingMaterial())
        {
            RingMID = UMaterialInstanceDynamic::Create(RingMat, this);
            RingMID->SetVectorParameterValue(TEXT("Color"), FactionRingColor);
            SelectRing->SetMaterial(0, RingMID);
        }
        SelectRing->SetVisibility(false);
    }
}

void AWW3Entity::UpdateSquadAndPostureVisuals(float Dt)
{
    if (Def.Category == EWW3Category::Infantry && SquadPivots.Num() == 4)
    {
        const float Ratio = GetHealthRatio();
        const int32 AliveCount = FMath::Clamp(FMath::CeilToInt(Ratio * 4.f), 1, 4);
        const bool bCrouched = bInDugout || (CurrentCover != EWW3CoverLevel::None) || IsSuppressed();
        const float TargetZScale = IsPinned() ? 0.56f : (bCrouched ? 0.74f : 1.0f);

        for (int32 i = 0; i < SquadPivots.Num(); ++i)
        {
            USceneComponent* Piv = SquadPivots[i];
            if (!Piv) continue;
            const bool bShow = (i < AliveCount);
            Piv->SetVisibility(bShow, true);
            if (bShow)
            {
                FVector CurS = Piv->GetRelativeScale3D();
                CurS.Z = FMath::FInterpTo(CurS.Z, TargetZScale, Dt, 8.f);
                Piv->SetRelativeScale3D(CurS);
            }
        }
    }

    // Damaged vehicles & buildings emit CoH3 dark battle smoke
    if (!bDead && (IsBuilding() || Def.Category == EWW3Category::Vehicle) && GetHealthRatio() < 0.48f)
    {
        SmokeTimer -= Dt;
        if (SmokeTimer <= 0.f && GM)
        {
            SmokeTimer = FMath::FRandRange(0.55f, 1.1f);
            GM->SpawnSmokePuff(GetActorLocation() + FVector(FMath::FRandRange(-80.f, 80.f), FMath::FRandRange(-80.f, 80.f), VisualHeight * 0.45f),
                               VisualRadius * 0.65f, 1.6f);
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
    if (Def.Category == EWW3Category::Aircraft) return 5400.f;
    return FMath::Max(2600.f, RangeUU() * 1.35f);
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

void AWW3Entity::OrderBuild(AWW3Entity* Site)
{
    BuildSite = Site;
    if (Site)
    {
        const FVector Dir = (GetActorLocation() - Site->GetActorLocation()).GetSafeNormal2D();
        MoveTarget = Site->GetActorLocation() + Dir * (Site->GetSelectRadius() + 140.f);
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
            Prop->InitCoverProp(EWW3CoverLevel::Dugout, SB, nullptr, FVector(1.85f), 480.f);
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

    TickMoraleAndSupply(Dt);
    TickCombat(Dt);
    TickMovement(Dt);
}

void AWW3Entity::TickConstruction(float Dt)
{
    float Rate = 1.f / FMath::Max(1.f, Def.BuildTimeSec);
    for (AWW3Entity* E : GM->Entities)
    {
        if (E && E->IsAlive() && E->Team == Team && E->Def.Cls == TEXT("dozer") &&
            FVector::DistSquared2D(E->GetActorLocation(), GetActorLocation()) < FMath::Square(VisualRadius + 480.f))
        {
            Rate *= 2.f;
            break;
        }
    }
    const float Before = BuildProgress;
    BuildProgress = FMath::Min(1.f, BuildProgress + Rate * Dt);
    Health = FMath::Min(MaxHealth, Health + (BuildProgress - Before) * MaxHealth * 0.9f);
    ModelPivot->SetRelativeScale3D(FVector(1.f, 1.f, FMath::Lerp(0.15f, 1.f, BuildProgress)));
    if (BuildProgress >= 1.f)
    {
        bConstructed = true;
        ModelPivot->SetRelativeScale3D(FVector::OneVector);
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
            Health = FMath::Min(MaxHealth, Health + MaxHealth * 0.015f * Dt);
        }
        if (Def.Cls == TEXT("dozer"))
        {
            Terr->RepairCraterAt(GetActorLocation(), Dt * 0.35f);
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
        Morale = FMath::Min(100.f, Morale + 2.8f * Dt * (F ? F->Morale.Courage : 1.f));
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
        if (RoutTimer <= 0.f) Morale = FMath::Max(Morale, 45.f);
    }
    else if (MorSub && Def.Category == EWW3Category::Infantry &&
             MorSub->ShouldUnitRout(Doctrine, GetMoraleRatio(), bInSupplyArea, bInLeaderAura, bFearlessBuff))
    {
        RoutTimer = 7.5f;
        bInDugout = false;
        if (AWW3Entity* HQ = GM->FindHQ(Team))
        {
            MoveTarget = HQ->GetActorLocation() + FVector(FMath::FRandRange(-600.f, 600.f), FMath::FRandRange(-600.f, 600.f), 0.f);
            MoveTarget.Z = BaseZ;
            bHasMove = true;
            AttackTarget = nullptr;
        }
    }
}

void AWW3Entity::TickMovement(float Dt)
{
    if (bInDugout) return;

    FVector Goal;
    bool bGo = false;
    if (AWW3Entity* T = AttackTarget.Get())
    {
        if (!T->IsAlive()) { AttackTarget = nullptr; }
        else
        {
            const float Dist = FVector::Dist2D(T->GetActorLocation(), GetActorLocation());
            if (Dist > RangeUU() * 0.92f + T->GetSelectRadius()) { Goal = T->GetActorLocation(); bGo = true; }
        }
    }
    if (!bGo && bHasMove)
    {
        if (bAttackMove && AttackTarget.IsValid()) { bGo = false; }
        else { Goal = MoveTarget; bGo = true; }
    }
    if (!bGo || Def.Speed <= 0.f) return;

    const EWW3SuppressionState SupSt = GetSuppressionState();
    if (SupSt == EWW3SuppressionState::Pinned && !IsRouting()) return;

    const float WeatherK = Def.Category == EWW3Category::Aircraft ? FMath::Max(0.3f, GM->CurrentWeather.Air) : GM->CurrentWeather.Spd;
    const float SupSpeedK = IsRouting() ? 1.28f : UWW3CombatSubsystem::GetSuppressionSpeedMultiplier(SupSt);
    const float Speed = Def.Speed * GM->UUPerSimPx * WeatherK * SupSpeedK;

    FVector Loc = GetActorLocation();
    FVector To = Goal - Loc; To.Z = 0.f;
    const float Dist = To.Size();
    if (Dist < 35.f)
    {
        if (bHasMove && !AttackTarget.IsValid()) bHasMove = false;
        return;
    }

    const FVector Dir = To / Dist;
    const float Step = FMath::Min(Dist, Speed * Dt);
    Loc += Dir * Step;
    Loc.Z = BaseZ + (Def.Category == EWW3Category::Aircraft ? FMath::Sin(GetWorld()->TimeSeconds * 1.7f + Team) * 32.f : 0.f);
    SetActorLocation(Loc);

    const FRotator Want(0.f, Dir.Rotation().Yaw, 0.f);
    SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), Want, Dt, 360.f));
    if (bHasMove && Dist - Step < 35.f && !AttackTarget.IsValid()) bHasMove = false;
}

AWW3Entity* AWW3Entity::FindTarget() const
{
    const float Range = RangeUU() * FMath::Max(0.5f, GM->CurrentWeather.Vis);
    const float ScanR = FMath::Max(Range, 1800.f);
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
        ScanTimer = 0.32f;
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
    const float FireRateK = UWW3CombatSubsystem::GetSuppressionFireRateMultiplier(GetSuppressionState());
    Cooldown = FMath::Max(0.15f, Def.Weapon.CooldownSec) / FMath::Max(0.25f, FireRateK);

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
    const float Dmg = Def.Weapon.Damage * GM->DamageMultiplier(Def.Weapon.Type, ArmorClass) * (F ? F->DamageMod : 1.f) * GM->CurrentWeather.Acc * MoraleDmgMult * CoverAttackBonus;

    T->ApplyHit(Dmg, this, Def.Weapon.Type);
    ShotCounter += 1.f;

    const FVector FwdDir = GetActorForwardVector().GetSafeNormal2D();
    const FVector Muzzle = GetActorLocation() + FwdDir * (VisualRadius * 0.75f) + FVector(0.f, 0.f, VisualHeight * 0.52f);
    const FVector HitLoc = T->GetActorLocation() + FVector(FMath::FRandRange(-55.f, 55.f), FMath::FRandRange(-55.f, 55.f), 55.f);
    const bool bHeavy = (Def.Category != EWW3Category::Infantry) || (Def.Weapon.Splash > 15.f);

    if (bHeavy || FMath::Fmod(ShotCounter, 2.f) < 1.f)
    {
        // Muzzle flash burst on cannon/heavy weapon fire
        if (bHeavy)
        {
            GM->SpawnImpactFX(Muzzle, 95.f, FLinearColor(1.f, 0.80f, 0.28f), 0.22f);
        }
        GM->SpawnProjectile(Muzzle, HitLoc, Def.Weapon.Type, Def.Weapon.Splash >= 30.f);
        GM->SpawnImpactFX(HitLoc, bHeavy ? 175.f + Def.Weapon.Splash * 3.f : 72.f, FLinearColor(1.f, 0.56f, 0.14f), bHeavy ? 0.85f : 0.35f);
        if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->ReportCombatEvent(bHeavy ? 0.16f : 0.05f);
            Aud->PlayWeaponSFX(Def.Weapon.Type, GetActorLocation(), bHeavy ? 0.62f : 0.35f);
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
                Aud->PlayExplosionSFX(GetActorLocation(), IsBuilding(), 0.78f);
            }
        }
    }

    if (GM)
    {
        GM->SpawnImpactFX(GetActorLocation() + FVector(0, 0, VisualHeight * 0.4f), VisualRadius * 2.6f, FLinearColor(1.f, 0.38f, 0.06f), 1.4f);
        GM->OnEntityDied(this, Killer);
    }

    SetActorEnableCollision(false);
    SetActorHiddenInGame(true);
    SetLifeSpan(0.1f);
}
