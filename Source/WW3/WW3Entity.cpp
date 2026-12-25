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
#include "Components/SceneComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

namespace
{
    const FName ColorParam(TEXT("Color"));
    const FName BaseColorParam(TEXT("BaseColor"));
    FLinearColor Darken(const FLinearColor& C, float K) { return FLinearColor(C.R * K, C.G * K, C.B * K, 1.f); }
}

AWW3Entity::AWW3Entity()
{
    PrimaryActorTick.bCanEverTick = true;
    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    auto MakePart = [this](const TCHAR* Name)
    {
        UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
        C->SetupAttachment(Root);
        C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        C->SetGenerateOverlapEvents(false);
        C->CastShadow = true;
        C->SetCanEverAffectNavigation(false);
        return C;
    };

    Body = MakePart(TEXT("Body"));
    Detail = MakePart(TEXT("Detail"));
    Barrel = MakePart(TEXT("Barrel"));
    FlagPole = MakePart(TEXT("FlagPole"));
    Banner = MakePart(TEXT("Banner"));
    BannerStripe = MakePart(TEXT("BannerStripe"));
    SelectRing = MakePart(TEXT("SelectRing"));
    SelectRing->CastShadow = false;
    SelectRing->SetVisibility(false);

    Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Body->SetCollisionObjectType(ECC_WorldDynamic);
    Body->SetCollisionResponseToAllChannels(ECR_Ignore);
    Body->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Tags.Add(TEXT("WW3_Entity"));
}

UStaticMeshComponent* AWW3Entity::SetupPart(UStaticMeshComponent* C, UStaticMesh* Mesh, UMaterialInterface* Mat, const FVector& Loc, const FVector& Scale, const FRotator& Rot)
{
    if (!C) return nullptr;
    C->SetStaticMesh(Mesh);
    if (Mat)
    {
        for (int32 i = 0; i < FMath::Max(1, C->GetNumMaterials()); ++i) C->SetMaterial(i, Mat);
    }
    C->SetRelativeLocation(Loc);
    C->SetRelativeScale3D(Scale);
    C->SetRelativeRotation(Rot);
    C->SetVisibility(Mesh != nullptr);
    return C;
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

    // Ammo capacity by unit archetype (WW3 supply-line ammo rule; unlimited in Test Range)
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
        Root->SetRelativeScale3D(FVector(1.f, 1.f, 0.15f));
    }
    ScanTimer = FMath::FRand() * 0.3f;
    CoverTimer = FMath::FRand() * 0.25f;
}

void AWW3Entity::BuildVisuals(const FWW3FactionDef& Faction)
{
    UMaterialInterface* Base = GM ? GM->BaseMaterial.Get() : nullptr;
    if (Base)
    {
        TeamMID = UMaterialInstanceDynamic::Create(Base, this);
        TeamMID->SetVectorParameterValue(ColorParam, Faction.Color);
        TeamMID->SetVectorParameterValue(BaseColorParam, Faction.Color);
        DarkMID = UMaterialInstanceDynamic::Create(Base, this);
        DarkMID->SetVectorParameterValue(ColorParam, Darken(Faction.Color, 0.35f));
        DarkMID->SetVectorParameterValue(BaseColorParam, Darken(Faction.Color, 0.35f));
        NeutralMID = UMaterialInstanceDynamic::Create(Base, this);
        NeutralMID->SetVectorParameterValue(ColorParam, FLinearColor(0.32f, 0.31f, 0.28f));
        RingMID = UMaterialInstanceDynamic::Create(Base, this);
        RingMID->SetVectorParameterValue(ColorParam, Team == 0 ? FLinearColor(0.18f, 0.96f, 0.38f) : FLinearColor(0.96f, 0.22f, 0.18f));
    }

    UStaticMesh* Cube = GM ? GM->CubeMesh.Get() : nullptr;
    UStaticMesh* Cyl = GM ? GM->CylinderMesh.Get() : nullptr;
    UStaticMesh* Cone = GM ? GM->ConeMesh.Get() : nullptr;
    UStaticMesh* Sphere = GM ? GM->SphereMesh.Get() : nullptr;
    UStaticMesh* Custom = GM ? GM->ResolveMesh(Def.MeshKey, NAME_None) : nullptr;
    bUsingImportedMesh = (Custom != nullptr);

    float FlagH = 260.f, FlagX = 0.f, FlagY = 0.f, BannerW = 0.55f, BannerH = 0.34f;

    if (bUsingImportedMesh)
    {
        // CoH3 Realistic Scaling: preserve imported GLB PBR materials & normalize mesh to realistic UE cm dimensions!
        const FBoxSphereBounds B = Custom->GetBounds();
        const FVector Size = B.BoxExtent * 2.f;
        const float MaxHoriz = FMath::Max3<float>((float)Size.X, (float)Size.Y, 1.f);
        const float HeightZ  = FMath::Max<float>((float)Size.Z, 1.f);

        float TargetDim = 200.f;
        bool bScaleByHeight = false;
        switch (Def.Category)
        {
            case EWW3Category::Infantry:
                TargetDim = Def.bLeader ? 240.f : 195.f;
                bScaleByHeight = true;
                VisualRadius = 80.f;
                VisualHeight = TargetDim + 35.f;
                FlagH = TargetDim + 95.f; FlagX = -25.f; BannerW = 0.42f; BannerH = 0.26f;
                break;
            case EWW3Category::Vehicle:
                TargetDim = FMath::Clamp(Def.Radius * 48.f, 440.f, 840.f);
                VisualRadius = TargetDim * 0.55f;
                VisualHeight = FMath::Clamp(TargetDim * 0.45f, 200.f, 360.f);
                FlagH = VisualHeight + 110.f; FlagX = -TargetDim * 0.32f; FlagY = TargetDim * 0.18f; BannerW = 0.50f; BannerH = 0.30f;
                break;
            case EWW3Category::Aircraft:
                TargetDim = FMath::Clamp(Def.Radius * 52.f, 520.f, 1150.f);
                VisualRadius = TargetDim * 0.5f;
                VisualHeight = 240.f;
                FlagH = 210.f; FlagX = -TargetDim * 0.35f; BannerW = 0.45f; BannerH = 0.26f;
                break;
            case EWW3Category::Naval:
                TargetDim = FMath::Clamp(Def.Radius * 55.f, 650.f, 1500.f);
                VisualRadius = TargetDim * 0.5f;
                VisualHeight = 320.f;
                FlagH = 380.f; FlagX = -TargetDim * 0.3f; BannerW = 0.65f; BannerH = 0.38f;
                break;
            case EWW3Category::Building:
            default:
                TargetDim = FMath::Clamp(Def.Footprint * (GM ? GM->UUPerSimPx : 10.f), 560.f, 1450.f);
                VisualRadius = TargetDim * 0.56f;
                VisualHeight = FMath::Clamp(TargetDim * 0.58f, 360.f, 820.f);
                FlagH = VisualHeight + 160.f; FlagX = -TargetDim * 0.36f; FlagY = -TargetDim * 0.36f; BannerW = 1.25f; BannerH = 0.72f;
                break;
        }

        const float UniformScale = TargetDim / (bScaleByHeight ? HeightZ : MaxHoriz);
        const float BottomZ = (B.Origin.Z - B.BoxExtent.Z) * UniformScale;

        // Auto-align glTF vehicles/aircraft/ships whose long axis imported along Y to UE +X forward
        const bool bAlignYaw90 = (Def.Category == EWW3Category::Vehicle || Def.Category == EWW3Category::Aircraft || Def.Category == EWW3Category::Naval)
                              && (Size.Y > Size.X * 1.20f);
        const FRotator MeshRot = bAlignYaw90 ? FRotator(0.f, -90.f, 0.f) : FRotator::ZeroRotator;
        const FVector LocalOffset = MeshRot.RotateVector(FVector(-B.Origin.X * UniformScale, -B.Origin.Y * UniformScale, 0.f));

        Body->SetStaticMesh(Custom);
        // Preserve imported GLB PBR materials for CoH3 hyper-realism!
        Body->SetRelativeLocation(FVector(LocalOffset.X, LocalOffset.Y, -BottomZ));
        Body->SetRelativeScale3D(FVector(UniformScale));
        Body->SetRelativeRotation(MeshRot);
        Body->SetVisibility(true);

        // Hide primitive placeholders when real 3D mesh is present
        Detail->SetVisibility(false);
        Barrel->SetVisibility(false);
    }
    else
    {
        // Clean basic-shape silhouette fallback (never invisible)
        switch (Def.Category)
        {
        case EWW3Category::Infantry:
        {
            const float S = Def.bLeader ? 1.25f : 1.f;
            VisualRadius = 70.f * S; VisualHeight = 260.f * S;
            SetupPart(Body, Cyl, TeamMID, FVector(0, 0, 100.f * S), FVector(0.8f, 0.8f, 2.0f) * S);
            SetupPart(Detail, Sphere, DarkMID, FVector(0, 0, 230.f * S), FVector(0.55f) * S);
            SetupPart(Barrel, Def.Weapon.Damage > 0 ? Cube : nullptr, NeutralMID, FVector(45.f, 20.f, 140.f) * S, FVector(0.9f, 0.12f, 0.12f) * S);
            FlagH = 340.f * S; FlagX = -35.f; BannerW = 0.55f; BannerH = 0.32f;
            break;
        }
        case EWW3Category::Vehicle:
        {
            const float L = FMath::Clamp(Def.Radius * 36.f, 340.f, 900.f);
            VisualRadius = L * 0.6f; VisualHeight = L * 0.55f;
            SetupPart(Body, Cube, TeamMID, FVector(0, 0, L * 0.17f), FVector(L / 100.f, L * 0.62f / 100.f, L * 0.3f / 100.f));
            const bool bTurret = Def.Weapon.Damage > 0.f;
            SetupPart(Detail, bTurret ? Cyl : Cube, DarkMID, FVector(bTurret ? -L * 0.05f : -L * 0.25f, 0, L * 0.38f), bTurret ? FVector(L * 0.42f / 100.f, L * 0.42f / 100.f, L * 0.16f / 100.f) : FVector(L * 0.35f / 100.f, L * 0.5f / 100.f, L * 0.22f / 100.f));
            SetupPart(Barrel, bTurret ? Cube : nullptr, NeutralMID, FVector(L * 0.33f, 0, L * 0.4f), FVector(L * 0.6f / 100.f, 0.1f, 0.1f));
            FlagH = L * 0.95f; FlagX = -L * 0.42f; FlagY = L * 0.22f; BannerW = 0.6f; BannerH = 0.36f;
            break;
        }
        case EWW3Category::Aircraft:
        {
            const float L = FMath::Clamp(Def.Radius * 40.f, 360.f, 900.f);
            VisualRadius = L * 0.55f; VisualHeight = L * 0.4f;
            SetupPart(Body, Cone, TeamMID, FVector(0, 0, 0), FVector(L * 0.3f / 100.f, L * 0.3f / 100.f, L / 100.f), FRotator(-90.f, 0.f, 0.f));
            SetupPart(Detail, Cube, DarkMID, FVector(-L * 0.1f, 0, 0), FVector(L * 0.28f / 100.f, L * 1.1f / 100.f, 0.08f));
            SetupPart(Barrel, Cube, DarkMID, FVector(-L * 0.42f, 0, L * 0.12f), FVector(L * 0.12f / 100.f, L * 0.4f / 100.f, 0.06f));
            FlagH = L * 0.45f; FlagX = -L * 0.45f; BannerW = 0.5f; BannerH = 0.3f;
            break;
        }
        case EWW3Category::Naval:
        {
            const float L = FMath::Clamp(Def.Radius * 45.f, 450.f, 1400.f);
            VisualRadius = L * 0.55f; VisualHeight = L * 0.45f;
            SetupPart(Body, Cube, TeamMID, FVector(0, 0, L * 0.08f), FVector(L / 100.f, L * 0.3f / 100.f, L * 0.16f / 100.f));
            SetupPart(Detail, Cube, DarkMID, FVector(-L * 0.12f, 0, L * 0.25f), FVector(L * 0.28f / 100.f, L * 0.2f / 100.f, L * 0.18f / 100.f));
            SetupPart(Barrel, Def.Weapon.Damage > 0 ? Cyl : nullptr, NeutralMID, FVector(L * 0.3f, 0, L * 0.2f), FVector(0.25f, 0.25f, 0.2f));
            FlagH = L * 0.6f; FlagX = -L * 0.35f; BannerW = 0.7f; BannerH = 0.4f;
            break;
        }
        case EWW3Category::Building:
        default:
        {
            const float F = FMath::Clamp(Def.Footprint * (GM ? GM->UUPerSimPx : 10.f), 400.f, 1500.f);
            VisualRadius = F * 0.6f; VisualHeight = F * 0.6f;
            const float H = F * (Def.Key == TEXT("hq") ? 0.5f : 0.38f);
            SetupPart(Body, Cube, TeamMID, FVector(0, 0, H * 0.5f), FVector(F / 100.f, F / 100.f, H / 100.f));
            SetupPart(Detail, Cube, DarkMID, FVector(F * 0.1f, -F * 0.1f, H + F * 0.06f), FVector(F * 0.55f / 100.f, F * 0.55f / 100.f, F * 0.12f / 100.f));
            const bool bArmed = Def.Weapon.Damage > 0.f;
            SetupPart(Barrel, bArmed ? Cube : nullptr, NeutralMID, FVector(F * 0.4f, 0, H + F * 0.12f), FVector(F * 0.6f / 100.f, 0.14f, 0.14f));
            FlagH = H + F * 0.55f; FlagX = -F * 0.42f; FlagY = -F * 0.42f; BannerW = 1.6f; BannerH = 0.95f;
            break;
        }
        }
    }

    // Compact tactical faction banner on Buildings, Leaders, and fallback units (subtle on real 3D units)
    const bool bShowBanner = IsBuilding() || Def.bLeader || !bUsingImportedMesh;
    if (bShowBanner)
    {
        SetupPart(FlagPole, Cyl, NeutralMID, FVector(FlagX, FlagY, FlagH * 0.5f), FVector(0.05f, 0.05f, FlagH / 100.f));
        const float BW = BannerW * 100.f, BH = BannerH * 100.f;
        SetupPart(Banner, Cube, TeamMID, FVector(FlagX + BW * 0.5f + 4.f, FlagY, FlagH - BH * 0.5f), FVector(BannerW, 0.03f, BannerH));
        SetupPart(BannerStripe, Cube, DarkMID, FVector(FlagX + BW * 0.5f + 4.f, FlagY, FlagH - BH * 0.5f), FVector(BannerW * 1.01f, 0.035f, BannerH * 0.28f));
    }
    else
    {
        FlagPole->SetVisibility(false);
        Banner->SetVisibility(false);
        BannerStripe->SetVisibility(false);
    }

    SetupPart(SelectRing, Cyl, RingMID, FVector(0, 0, 5.f), FVector(VisualRadius * 2.2f / 100.f, VisualRadius * 2.2f / 100.f, 0.04f));
    SelectRing->SetVisibility(false);
    if (Body) { Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly); }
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
    if (SelectRing) SelectRing->SetVisibility(bNew);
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
        MoveTarget = Site->GetActorLocation() + Dir * (Site->GetSelectRadius() + 120.f);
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

    // Spawn physical sandbag dugout prop registered into Tactix CoverSystem
    if (UWorld* W = GetWorld(); W && GM && !DugoutProp.IsValid())
    {
        FActorSpawnParameters P;
        P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        if (AWW3CoverPropActor* Prop = W->SpawnActor<AWW3CoverPropActor>(AWW3CoverPropActor::StaticClass(), GetActorLocation(), GetActorRotation(), P))
        {
            UStaticMesh* SB = GM->ResolveMesh(TEXT("/Game/ImportedFromBrowser/Models/sandbag/StaticMeshes/sandbag"), TEXT("Cube"));
            Prop->OwnerTeam = Team;
            Prop->InitCoverProp(EWW3CoverLevel::Dugout, SB, NeutralMID, SB == GM->CubeMesh ? FVector(2.2f, 2.2f, 0.7f) : FVector(1.8f), 450.f);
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
    Root->SetRelativeScale3D(FVector(1.f, 1.f, FMath::Lerp(0.15f, 1.f, BuildProgress)));
    if (BuildProgress >= 1.f)
    {
        bConstructed = true;
        Root->SetRelativeScale3D(FVector::OneVector);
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

    // 1. Supply area check & ammo refill + Field Hospital healing
    if (UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr)
    {
        bInSupplyArea = (GM->MatchMode == EWW3MatchMode::TestRange) || Terr->IsInSupplyArea(Team, GetActorLocation());
        if (bInSupplyArea && MaxAmmo > 0.f && Ammo < MaxAmmo)
        {
            Ammo = FMath::Min(MaxAmmo, Ammo + Dt * 2.5f);
        }
        // Field Hospital: heals friendly infantry within 2600 UU (1.5% HP/sec)
        if (Def.Category == EWW3Category::Infantry && Health < MaxHealth && Terr->IsNearFriendlyHospital(Team, GetActorLocation()))
        {
            Health = FMath::Min(MaxHealth, Health + MaxHealth * 0.015f * Dt);
        }
        // Dozer automatically repairs nearby road craters
        if (Def.Cls == TEXT("dozer"))
        {
            Terr->RepairCraterAt(GetActorLocation(), Dt * 0.35f);
        }
    }

    // 2. Periodic directional cover evaluation via Tactix::FTactixCoverSystem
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

    // 3. Suppression decay & morale recovery
    const float CoverRecoveryMult = (CurrentCover != EWW3CoverLevel::None) ? 1.45f : 1.f;
    Suppression = FMath::Max(0.f, Suppression - UWW3CombatSubsystem::SuppressionDecaySec * CoverRecoveryMult * Dt);
    if (!IsSuppressed())
    {
        Morale = FMath::Min(100.f, Morale + 2.8f * Dt * (F ? F->Morale.Courage : 1.f));
    }

    // 4. Leader aura & active leader buff check + 4-Doctrine Rout Check (Zealous NEVER routs!)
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

    // Consume ammo in Battle mode (unlimited in Test Range)
    if (GM->MatchMode != EWW3MatchMode::TestRange && MaxAmmo > 0.f)
    {
        Ammo = FMath::Max(0.f, Ammo - 1.f);
    }

    const FWW3FactionDef* F = GM->GetFaction(FactionKey);
    const float FireRateK = UWW3CombatSubsystem::GetSuppressionFireRateMultiplier(GetSuppressionState());
    Cooldown = FMath::Max(0.15f, Def.Weapon.CooldownSec) / FMath::Max(0.25f, FireRateK);

    // Morale + Zealous Fervor + Leader Aura damage bonuses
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

    // Asymmetric Warfare stationary/cover bonus for Shia/resistance factions
    float CoverAttackBonus = (CurrentCover != EWW3CoverLevel::None && !bHasMove) ? 1.15f : 1.f;

    const FName ArmorClass = T->Def.Category == EWW3Category::Aircraft ? FName(TEXT("air")) : (T->IsBuilding() ? FName(TEXT("bld")) : T->Def.Armor);
    const float Dmg = Def.Weapon.Damage * GM->DamageMultiplier(Def.Weapon.Type, ArmorClass) * (F ? F->DamageMod : 1.f) * GM->CurrentWeather.Acc * MoraleDmgMult * CoverAttackBonus;

    T->ApplyHit(Dmg, this, Def.Weapon.Type);
    ShotCounter += 1.f;

    const FVector Muzzle = GetActorLocation() + FVector(0.f, 0.f, VisualHeight * 0.55f);
    const FVector HitLoc = T->GetActorLocation() + FVector(FMath::FRandRange(-55.f, 55.f), FMath::FRandRange(-55.f, 55.f), 55.f);
    const bool bHeavy = (Def.Category != EWW3Category::Infantry) || (Def.Weapon.Splash > 15.f);

    // Visible ballistic projectile / tracer + muzzle & impact FX + dynamic combat audio
    if (bHeavy || FMath::Fmod(ShotCounter, 2.f) < 1.f)
    {
        GM->SpawnProjectile(Muzzle, HitLoc, Def.Weapon.Type, Def.Weapon.Splash >= 30.f);
        GM->SpawnImpactFX(HitLoc, bHeavy ? 140.f + Def.Weapon.Splash * 3.f : 65.f, FLinearColor(1.f, 0.58f, 0.14f), bHeavy ? 0.55f : 0.25f);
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

    // Splash damage + cover prop destruction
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
    // Evaluate directional CoH3 cover against attacker position!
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
        // Zealous: fervor rises as comrades fall!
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
        GM->SpawnImpactFX(GetActorLocation() + FVector(0, 0, VisualHeight * 0.4f), VisualRadius * 2.4f, FLinearColor(1.f, 0.38f, 0.06f), 1.05f);
        GM->OnEntityDied(this, Killer);
    }

    SetActorEnableCollision(false);
    SetActorHiddenInGame(true);
    SetLifeSpan(0.1f);
}
