#include "WW3Entity.h"
#include "WW3.h"
#include "WW3GameMode.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

namespace
{
    const FName ColorParam(TEXT("Color"));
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
    // Body is the pick target for clicks / right-click attack traces (Visibility channel only).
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
    if (Mat) { for (int32 i = 0; i < FMath::Max(1, C->GetNumMaterials()); ++i) C->SetMaterial(i, Mat); }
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
    bConstructed = bStartConstructed || !IsBuilding();
    BuildProgress = bConstructed ? 1.f : 0.02f;
    if (IsBuilding() && !bConstructed) Health = MaxHealth * 0.1f;
    Tags.Add(IsBuilding() ? FName(TEXT("WW3_Building")) : FName(TEXT("WW3_Unit")));
    BuildVisuals(Faction);
    BaseZ = GetActorLocation().Z;
    if (Def.Category == EWW3Category::Aircraft)
    {
        BaseZ = 900.f;
        SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, BaseZ));
    }
    if (!bConstructed) { Root->SetRelativeScale3D(FVector(1.f, 1.f, 0.15f)); }
    ScanTimer = FMath::FRand() * 0.3f;
}

void AWW3Entity::BuildVisuals(const FWW3FactionDef& Faction)
{
    UMaterialInterface* Base = GM ? GM->BaseMaterial.Get() : nullptr;
    if (Base)
    {
        TeamMID = UMaterialInstanceDynamic::Create(Base, this);
        TeamMID->SetVectorParameterValue(ColorParam, Faction.Color);
        DarkMID = UMaterialInstanceDynamic::Create(Base, this);
        DarkMID->SetVectorParameterValue(ColorParam, Darken(Faction.Color, 0.35f));
        NeutralMID = UMaterialInstanceDynamic::Create(Base, this);
        NeutralMID->SetVectorParameterValue(ColorParam, FLinearColor(0.32f, 0.31f, 0.28f));
        RingMID = UMaterialInstanceDynamic::Create(Base, this);
        RingMID->SetVectorParameterValue(ColorParam, FLinearColor(0.15f, 1.f, 0.35f));
    }
    UStaticMesh* Cube = GM ? GM->CubeMesh.Get() : nullptr;
    UStaticMesh* Cyl = GM ? GM->CylinderMesh.Get() : nullptr;
    UStaticMesh* Cone = GM ? GM->ConeMesh.Get() : nullptr;
    UStaticMesh* Sphere = GM ? GM->SphereMesh.Get() : nullptr;
    UStaticMesh* Custom = GM ? GM->ResolveMesh(Def.MeshKey, NAME_None) : nullptr;

    float FlagH = 300.f, FlagX = 0.f, FlagY = 0.f, BannerW = 0.7f, BannerH = 0.42f;
    switch (Def.Category)
    {
    case EWW3Category::Infantry:
    {
        const float S = Def.bLeader ? 1.25f : 1.f;
        VisualRadius = 70.f * S; VisualHeight = 260.f * S;
        SetupPart(Body, Custom ? Custom : Cyl, TeamMID, FVector(0, 0, 100.f * S), FVector(0.8f, 0.8f, 2.0f) * S);
        SetupPart(Detail, Sphere, DarkMID, FVector(0, 0, 230.f * S), FVector(0.55f) * S);
        SetupPart(Barrel, Def.Weapon.Damage > 0 ? Cube : nullptr, NeutralMID, FVector(45.f, 20.f, 140.f) * S, FVector(0.9f, 0.12f, 0.12f) * S);
        FlagH = 340.f * S; FlagX = -35.f; BannerW = 0.55f; BannerH = 0.32f;
        break;
    }
    case EWW3Category::Vehicle:
    {
        const float L = FMath::Clamp(Def.Radius * 36.f, 320.f, 900.f);
        VisualRadius = L * 0.6f; VisualHeight = L * 0.55f;
        SetupPart(Body, Custom ? Custom : Cube, TeamMID, FVector(0, 0, L * 0.17f), FVector(L / 100.f, L * 0.62f / 100.f, L * 0.3f / 100.f));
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
        SetupPart(Body, Custom ? Custom : Cone, TeamMID, FVector(0, 0, 0), FVector(L * 0.3f / 100.f, L * 0.3f / 100.f, L / 100.f), FRotator(-90.f, 0.f, 0.f));
        SetupPart(Detail, Cube, DarkMID, FVector(-L * 0.1f, 0, 0), FVector(L * 0.28f / 100.f, L * 1.1f / 100.f, 0.08f));
        SetupPart(Barrel, Cube, DarkMID, FVector(-L * 0.42f, 0, L * 0.12f), FVector(L * 0.12f / 100.f, L * 0.4f / 100.f, 0.06f));
        FlagH = L * 0.45f; FlagX = -L * 0.45f; BannerW = 0.5f; BannerH = 0.3f;
        break;
    }
    case EWW3Category::Naval:
    {
        const float L = FMath::Clamp(Def.Radius * 45.f, 450.f, 1400.f);
        VisualRadius = L * 0.55f; VisualHeight = L * 0.45f;
        SetupPart(Body, Custom ? Custom : Cube, TeamMID, FVector(0, 0, L * 0.08f), FVector(L / 100.f, L * 0.3f / 100.f, L * 0.16f / 100.f));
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
        SetupPart(Body, Custom ? Custom : Cube, TeamMID, FVector(0, 0, H * 0.5f), FVector(F / 100.f, F / 100.f, H / 100.f));
        SetupPart(Detail, Cube, DarkMID, FVector(F * 0.1f, -F * 0.1f, H + F * 0.06f), FVector(F * 0.55f / 100.f, F * 0.55f / 100.f, F * 0.12f / 100.f));
        const bool bArmed = Def.Weapon.Damage > 0.f;
        SetupPart(Barrel, bArmed ? Cube : nullptr, NeutralMID, FVector(F * 0.4f, 0, H + F * 0.12f), FVector(F * 0.6f / 100.f, 0.14f, 0.14f));
        FlagH = H + F * 0.55f; FlagX = -F * 0.42f; FlagY = -F * 0.42f; BannerW = 1.6f; BannerH = 0.95f;
        break;
    }
    }

    // Upright faction flag / banner (always present).
    SetupPart(FlagPole, Cyl, NeutralMID, FVector(FlagX, FlagY, FlagH * 0.5f), FVector(0.06f, 0.06f, FlagH / 100.f));
    const float BW = BannerW * 100.f, BH = BannerH * 100.f;
    SetupPart(Banner, Cube, TeamMID, FVector(FlagX + BW * 0.5f + 4.f, FlagY, FlagH - BH * 0.5f), FVector(BannerW, 0.035f, BannerH));
    SetupPart(BannerStripe, Cube, DarkMID, FVector(FlagX + BW * 0.5f + 4.f, FlagY, FlagH - BH * 0.5f), FVector(BannerW * 1.01f, 0.04f, BannerH * 0.3f));
    SetupPart(SelectRing, Cyl, RingMID, FVector(0, 0, 4.f), FVector(VisualRadius * 2.3f / 100.f, VisualRadius * 2.3f / 100.f, 0.04f));
    SelectRing->SetVisibility(false);
    // Make the pick volume cover the whole footprint even for thin shapes.
    if (Body) { Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly); }
    for (UStaticMeshComponent* C : { Body.Get(), Detail.Get(), Barrel.Get(), FlagPole.Get(), Banner.Get(), BannerStripe.Get() })
    {
        if (C && !C->GetStaticMesh()) C->SetVisibility(false);
    }
}

float AWW3Entity::RangeUU() const
{
    const float K = GM ? GM->UUPerSimPx : 10.f;
    return FMath::Max(350.f, Def.Weapon.Range * K);
}

bool AWW3Entity::IsSuppressed() const { return GM && Suppression >= GM->SuppressedAt; }
bool AWW3Entity::IsPinned() const { return GM && Suppression >= GM->PinnedAt; }

void AWW3Entity::SetSelected(bool bNew)
{
    bSelected = bNew;
    if (SelectRing) SelectRing->SetVisibility(bNew);
}

void AWW3Entity::OrderMove(const FVector& Dest, bool bInAttackMove)
{
    if (IsBuilding()) { RallyPoint = Dest; bHasRally = true; return; }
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
    TickMorale(Dt);
    TickCombat(Dt);
    TickMovement(Dt);
}

void AWW3Entity::TickConstruction(float Dt)
{
    float Rate = 1.f / FMath::Max(1.f, Def.BuildTimeSec);
    // A friendly dozer working next to the site doubles construction speed.
    for (AWW3Entity* E : GM->Entities)
    {
        if (E && E->IsAlive() && E->Team == Team && E->Def.Cls == TEXT("dozer") &&
            FVector::DistSquared2D(E->GetActorLocation(), GetActorLocation()) < FMath::Square(VisualRadius + 450.f)) { Rate *= 2.f; break; }
    }
    const float Before = BuildProgress;
    BuildProgress = FMath::Min(1.f, BuildProgress + Rate * Dt);
    Health = FMath::Min(MaxHealth, Health + (BuildProgress - Before) * MaxHealth * 0.9f);
    Root->SetRelativeScale3D(FVector(1.f, 1.f, FMath::Lerp(0.15f, 1.f, BuildProgress)));
    if (BuildProgress >= 1.f)
    {
        bConstructed = true;
        Root->SetRelativeScale3D(FVector::OneVector);
        WW3_LOG(TEXT("Team %d finished building %s"), Team, *Def.Name);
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

void AWW3Entity::TickMorale(float Dt)
{
    const FWW3FactionDef* F = GM->GetFaction(FactionKey);
    Suppression = FMath::Max(0.f, Suppression - GM->SuppressionRecover * Dt);
    if (!IsSuppressed()) Morale = FMath::Min(100.f, Morale + 2.5f * Dt * (F ? F->Morale.Courage : 1.f));
    if (RoutTimer > 0.f)
    {
        RoutTimer -= Dt;
        if (RoutTimer <= 0.f) { Morale = FMath::Max(Morale, 45.f); }
    }
    else if (F && F->Morale.Rout > 0.f && Morale < 15.f && Def.Category == EWW3Category::Infantry)
    {
        // Break and fall back to the HQ (Zealous styles have Rout == 0 and never do this).
        RoutTimer = 8.f;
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
        // Attack-move: halt while something is in range.
        if (bAttackMove && AttackTarget.IsValid()) { bGo = false; }
        else { Goal = MoveTarget; bGo = true; }
    }
    if (!bGo || Def.Speed <= 0.f) return;
    if (IsPinned() && !IsRouting()) return;

    const float WeatherK = Def.Category == EWW3Category::Aircraft ? FMath::Max(0.3f, GM->CurrentWeather.Air) : GM->CurrentWeather.Spd;
    float Speed = Def.Speed * GM->UUPerSimPx * WeatherK * (IsSuppressed() ? 0.55f : 1.f) * (IsRouting() ? 1.3f : 1.f);
    if (Def.Category == EWW3Category::Aircraft) Speed *= 1.0f;
    FVector Loc = GetActorLocation();
    FVector To = Goal - Loc; To.Z = 0.f;
    const float Dist = To.Size();
    if (Dist < 30.f)
    {
        if (bHasMove && !AttackTarget.IsValid()) bHasMove = false;
        return;
    }
    const FVector Dir = To / Dist;
    const float Step = FMath::Min(Dist, Speed * Dt);
    Loc += Dir * Step;
    Loc.Z = BaseZ + (Def.Category == EWW3Category::Aircraft ? FMath::Sin(GetWorld()->TimeSeconds * 1.7f + Team) * 30.f : 0.f);
    SetActorLocation(Loc);
    const FRotator Want(0.f, Dir.Rotation().Yaw, 0.f);
    SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), Want, Dt, 360.f));
    if (bHasMove && Dist - Step < 30.f && !AttackTarget.IsValid()) bHasMove = false;
}

AWW3Entity* AWW3Entity::FindTarget() const
{
    const float Range = RangeUU() * FMath::Max(0.5f, GM->CurrentWeather.Vis);
    const float ScanR = FMath::Max(Range, 1500.f);
    AWW3Entity* Best = nullptr;
    float BestScore = TNumericLimits<float>::Max();
    const FVector Me = GetActorLocation();
    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive() || !GM->AreEnemies(Team, E->Team)) continue;
        if (E->Def.Category == EWW3Category::Aircraft && Def.Weapon.AntiAir <= 0) continue;
        if (E->Def.Category != EWW3Category::Aircraft && Def.Weapon.AntiAir >= 2) continue; // pure SAMs
        const float D = FVector::Dist2D(Me, E->GetActorLocation()) - E->GetSelectRadius();
        if (D > ScanR) continue;
        const float Score = D + (E->IsBuilding() ? 800.f : 0.f);
        if (Score < BestScore) { BestScore = Score; Best = E; }
    }
    return Best;
}

void AWW3Entity::TickCombat(float Dt)
{
    if (Def.Weapon.Damage <= 0.f || Def.bNoAttack) return;
    Cooldown -= Dt;
    if (IsRouting()) return;
    ScanTimer -= Dt;
    AWW3Entity* T = AttackTarget.Get();
    if (T && !T->IsAlive()) { AttackTarget = nullptr; T = nullptr; }
    if (!T && ScanTimer <= 0.f)
    {
        ScanTimer = 0.35f;
        AWW3Entity* Found = FindTarget();
        // Idle or attack-moving units acquire targets; units on a plain move order hold fire-and-move.
        if (Found && (IsBuilding() || !bHasMove || bAttackMove))
        {
            const float D = FVector::Dist2D(Found->GetActorLocation(), GetActorLocation()) - Found->GetSelectRadius();
            if (D <= RangeUU() || !IsBuilding()) { AttackTarget = Found; T = Found; }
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
        if (IsBuilding()) AttackTarget = nullptr;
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
    if (!T) return;
    const FWW3FactionDef* F = GM->GetFaction(FactionKey);
    const float SupK = IsSuppressed() ? 1.6f : 1.f;
    Cooldown = FMath::Max(0.15f, Def.Weapon.CooldownSec) * SupK;
    const FName ArmorClass = T->Def.Category == EWW3Category::Aircraft ? FName(TEXT("air")) : (T->IsBuilding() ? FName(TEXT("bld")) : T->Def.Armor);
    float Dmg = Def.Weapon.Damage * GM->DamageMultiplier(Def.Weapon.Type, ArmorClass) * (F ? F->DamageMod : 1.f) * GM->CurrentWeather.Acc;
    if (IsSuppressed()) Dmg *= 0.6f;
    T->ApplyHit(Dmg, this);
    ShotCounter += 1.f;
    const bool bBig = Def.Category != EWW3Category::Infantry;
    if (bBig || FMath::Fmod(ShotCounter, 3.f) < 1.f)
    {
        const FVector Hit = T->GetActorLocation() + FVector(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(-60.f, 60.f), T->GetTopZ() * 0.f + 60.f);
        GM->SpawnImpactFX(Hit, bBig ? 140.f + Def.Weapon.Splash * 3.f : 60.f, FLinearColor(1.f, 0.55f, 0.12f), bBig ? 0.5f : 0.25f);
        GM->PlayCue(Def.AudioCueKey, GetActorLocation(), bBig ? 0.5f : 0.25f);
    }
    // Splash damage
    if (Def.Weapon.Splash > 0.f)
    {
        const float R = Def.Weapon.Splash * GM->UUPerSimPx;
        for (AWW3Entity* E : GM->Entities)
        {
            if (E && E != T && E->IsAlive() && GM->AreEnemies(Team, E->Team) && FVector::DistSquared2D(E->GetActorLocation(), T->GetActorLocation()) < R * R)
            {
                E->ApplyHit(Dmg * 0.4f, this);
            }
        }
    }
}

void AWW3Entity::ApplyHit(float Damage, AWW3Entity* Attacker)
{
    if (!IsAlive() || Damage <= 0.f) return;
    Health -= Damage;
    if (!IsBuilding())
    {
        const FWW3FactionDef* F = GM ? GM->GetFaction(FactionKey) : nullptr;
        const float Frac = Damage / FMath::Max(1.f, MaxHealth);
        const bool bInf = Def.Category == EWW3Category::Infantry;
        Suppression = FMath::Min(1.f, Suppression + Frac * (bInf ? 2.2f : 0.6f));
        const float Courage = F ? FMath::Max(0.3f, F->Morale.Courage) : 1.f;
        Morale = FMath::Max(0.f, Morale - Frac * 45.f / Courage);
        if (Attacker && !AttackTarget.IsValid() && IsCombatUnit() && !bHasMove) AttackTarget = Attacker;
    }
    if (Health <= 0.f) Die(Attacker);
}

void AWW3Entity::AddMoraleShock(float Amount)
{
    if (IsBuilding()) return;
    const FWW3FactionDef* F = GM ? GM->GetFaction(FactionKey) : nullptr;
    if (F && F->Morale.Rout <= 0.f)
    {
        // Zealous: fervour instead of fear.
        Morale = FMath::Min(100.f, Morale + Amount * 0.3f);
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
    if (GM)
    {
        GM->SpawnImpactFX(GetActorLocation() + FVector(0, 0, VisualHeight * 0.4f), VisualRadius * 2.2f, FLinearColor(1.f, 0.35f, 0.05f), 1.0f);
        GM->OnEntityDied(this, Killer);
    }
    SetActorEnableCollision(false);
    SetActorHiddenInGame(true);
    SetLifeSpan(0.1f);
}
