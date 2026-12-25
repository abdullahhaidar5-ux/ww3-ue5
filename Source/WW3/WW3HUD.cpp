#include "WW3HUD.h"
#include "WW3GameMode.h"
#include "WW3PlayerController.h"
#include "WW3Entity.h"
#include "WW3TerritorySubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "WW3TacticalHUDHelper.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

void AWW3HUD::DrawHUD()
{
    Super::DrawHUD();
    if (!Canvas) return;

    ClickRects.Reset();
    Minimap.ComputeRect(Canvas->ClipX, Canvas->ClipY);

    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());

    if (PC && PC->bShowSupplyOverlay) DrawSupplyLineOverlay();
    DrawCapturableBadges();
    DrawUnitBars();
    DrawMarqueeAndMarkers();
    DrawTopBar();
    DrawTacticalMinimap();
    DrawBottomCommandBar();

    if (GM && GM->bInMainMenu)
    {
        DrawMainMenuOverlay();
    }
}

void AWW3HUD::RegisterClickRect(float X, float Y, float W, float H, FName Action, int32 Param)
{
    FClickableRect R;
    R.Pos = FVector2D(X, Y);
    R.Size = FVector2D(W, H);
    R.Action = Action;
    R.Param = Param;
    ClickRects.Add(R);
}

bool AWW3HUD::HandleLeftClick(const FVector2D& ScreenPos)
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return false;

    // 1. Check registered HUD/Menu buttons (top-most first)
    for (int32 i = ClickRects.Num() - 1; i >= 0; --i)
    {
        const FClickableRect& R = ClickRects[i];
        if (ScreenPos.X >= R.Pos.X && ScreenPos.X <= R.Pos.X + R.Size.X &&
            ScreenPos.Y >= R.Pos.Y && ScreenPos.Y <= R.Pos.Y + R.Size.Y)
        {
            if (R.Action == TEXT("Slot"))             PC->TriggerSlot(R.Param);
            else if (R.Action == TEXT("DigIn"))       PC->OrderSelectedDigIn();
            else if (R.Action == TEXT("Leader"))      PC->ActivateLeaderAbility();
            else if (R.Action == TEXT("GenPower"))    PC->BeginGeneralPowerTargeting();
            else if (R.Action == TEXT("Superweapon")) PC->BeginSuperweaponTargeting();
            else if (R.Action == TEXT("Supply"))      PC->ToggleSupplyOverlay();
            else if (R.Action == TEXT("Upgrade"))
            {
                FString Why;
                if (GM->TryResearchUpgrade(PC->PlayerTeam, R.Param, &Why)) PC->ShowNotice(Why, 2.5f);
                else if (!Why.IsEmpty()) PC->ShowNotice(Why, 2.f);
            }
            else if (R.Action == TEXT("MenuToggle"))  { GM->bInMainMenu = !GM->bInMainMenu; MenuSubPage = 0; }
            else if (R.Action == TEXT("MenuResume"))  { GM->bInMainMenu = false; }
            else if (R.Action == TEXT("MenuSetup"))   { MenuSubPage = 1; }
            else if (R.Action == TEXT("MenuBack"))    { MenuSubPage = 0; }
            else if (R.Action == TEXT("StartBattle"))
            {
                GM->bInMainMenu = false;
                GM->RestartMatch(EWW3MatchMode::Battle, GM->PlayerFaction, GM->EnemyFaction, GM->SelectedMapIndex);
                PC->JumpCameraToHQ();
            }
            else if (R.Action == TEXT("StartTestRange"))
            {
                GM->bInMainMenu = false;
                GM->RestartMatch(EWW3MatchMode::TestRange, GM->PlayerFaction, GM->EnemyFaction, GM->SelectedMapIndex);
                PC->JumpCameraToHQ();
            }
            else if (R.Action == TEXT("PickPlayerFac") && GM->FactionOrder.IsValidIndex(R.Param))
            {
                GM->PlayerFaction = GM->FactionOrder[R.Param];
            }
            else if (R.Action == TEXT("PickEnemyFac") && GM->FactionOrder.IsValidIndex(R.Param))
            {
                GM->EnemyFaction = GM->FactionOrder[R.Param];
            }
            else if (R.Action == TEXT("NextMap") && GM->Maps.Num() > 0)
            {
                GM->SelectedMapIndex = (GM->SelectedMapIndex + 1) % GM->Maps.Num();
            }
            else if (R.Action == TEXT("PrevMap") && GM->Maps.Num() > 0)
            {
                GM->SelectedMapIndex = (GM->SelectedMapIndex - 1 + GM->Maps.Num()) % GM->Maps.Num();
            }
            return true;
        }
    }

    // 2. Check interactive Minimap click-to-pan
    FVector MiniWorld;
    if (!GM->bInMainMenu && Minimap.ScreenToWorld(ScreenPos, MiniWorld))
    {
        PC->JumpCameraToWorld(MiniWorld);
        return true;
    }

    return GM->bInMainMenu;
}

bool AWW3HUD::HandleMinimapRightClick(const FVector2D& ScreenPos, FVector& OutWorld) const
{
    return Minimap.ScreenToWorld(ScreenPos, OutWorld);
}

void AWW3HUD::DrawShadowText(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale)
{
    UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
    if (!Font || !Canvas) return;
    FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Text), Font, Color);
    Item.Scale = FVector2D(Scale, Scale);
    Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.92f));
    Canvas->DrawItem(Item);
}

void AWW3HUD::DrawSupplyLineOverlay()
{
    UWorld* W = GetWorld();
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    if (!Terr || !PC) return;

    const TArray<FWW3SupplyNode>& Nodes = Terr->GetRoadNodes();
    for (int32 i = 0; i < Nodes.Num(); ++i)
    {
        for (int32 Nb : Nodes[i].Neighbors)
        {
            if (Nb <= i || !Nodes.IsValidIndex(Nb)) continue;
            const FVector PA = Project(Nodes[i].Location + FVector(0, 0, 25.f));
            const FVector PB = Project(Nodes[Nb].Location + FVector(0, 0, 25.f));
            if (PA.Z <= 0.f || PB.Z <= 0.f) continue;

            const bool bCut = Terr->IsEdgeCutByCrater(i, Nb);
            const bool bPly = Terr->IsNodeSuppliedForTeam(PC->PlayerTeam, i) && Terr->IsNodeSuppliedForTeam(PC->PlayerTeam, Nb);
            const bool bEne = Terr->IsNodeSuppliedForTeam(1 - PC->PlayerTeam, i) && Terr->IsNodeSuppliedForTeam(1 - PC->PlayerTeam, Nb);

            FLinearColor C(0.60f, 0.60f, 0.56f, 0.35f);
            if (bCut)      C = FLinearColor(0.98f, 0.42f, 0.08f, 0.78f);
            else if (bPly) C = FLinearColor(0.20f, 0.92f, 0.38f, 0.52f);
            else if (bEne) C = FLinearColor(0.92f, 0.24f, 0.20f, 0.46f);

            DrawLine(PA.X, PA.Y, PB.X, PB.Y, C, bCut ? 3.f : 2.2f);
        }
    }
}

void AWW3HUD::DrawCapturableBadges()
{
    UWorld* W = GetWorld();
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    if (!Terr || !PC) return;

    for (const FWW3CapturableRecord& Site : Terr->GetCapturables())
    {
        if (Site.bDestroyed) continue;
        const FVector Proj = Project(Site.Location + FVector(0, 0, 520.f));
        if (Proj.Z <= 0.f || Proj.X < 0.f || Proj.X > Canvas->ClipX || Proj.Y < 48.f || Proj.Y > Canvas->ClipY - 96.f) continue;

        FLinearColor Col(0.92f, 0.86f, 0.55f, 0.95f);
        if (Site.OwnerTeam == PC->PlayerTeam) Col = FLinearColor(0.24f, 0.95f, 0.42f, 0.98f);
        else if (Site.OwnerTeam >= 0)         Col = FLinearColor(0.96f, 0.26f, 0.22f, 0.98f);

        const float WBox = 104.f;
        DrawRect(FLinearColor(0.04f, 0.05f, 0.06f, 0.80f), Proj.X - WBox * 0.5f, Proj.Y - 14.f, WBox, 22.f);
        DrawShadowText(Site.DisplayName, Proj.X - WBox * 0.5f + 5.f, Proj.Y - 12.f, Col, 0.82f);

        if (Site.CaptureProgress > 0.01f)
        {
            DrawRect(FLinearColor(0.1f, 0.1f, 0.1f, 0.9f), Proj.X - WBox * 0.5f + 4.f, Proj.Y + 2.f, WBox - 8.f, 4.f);
            DrawRect(FLinearColor(1.f, 0.82f, 0.20f, 1.f), Proj.X - WBox * 0.5f + 4.f, Proj.Y + 2.f, (WBox - 8.f) * Site.CaptureProgress, 4.f);
        }
    }
}

void AWW3HUD::DrawTopBar()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    if (!GM || !PC) return;

    const float BarW = Canvas->ClipX;
    const float BarH = 48.f;
    DrawRect(FLinearColor(0.03f, 0.045f, 0.06f, 0.92f), 0.f, 0.f, BarW, BarH);
    DrawLine(0.f, BarH, BarW, BarH, FLinearColor(0.76f, 0.62f, 0.24f, 0.88f), 1.5f);

    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    if (!T || !F) return;

    DrawRect(F->Color, 10.f, 8.f, 16.f, 32.f);

    const int32 CapsOwned = Terr ? Terr->CountCapturablesOwned(PC->PlayerTeam) : 0;
    const int32 CapsTotal = Terr ? Terr->GetCapturables().Num() : 0;
    const FString ModeTag = (GM->MatchMode == EWW3MatchMode::TestRange) ? TEXT("TEST RANGE") : TEXT("BATTLE");
    const FString MapName = GM->GetCurrentMap() ? GM->GetCurrentMap()->Name : TEXT("Skirmish");

    const FString Line1 = FString::Printf(
        TEXT("%s  [%s]  |  $%d (+%.0f/s)  |  PWR %d/%d%s  |  SITES %d/%d  |  MORALE %.0f%%  |  %s  %s (%s)"),
        *F->Name, *ModeTag,
        FMath::FloorToInt(T->Funds), T->LastIncomePerSec,
        T->PowerMade, T->PowerUsed, T->HasLowPower() ? TEXT(" LOW!") : TEXT(""),
        CapsOwned, CapsTotal,
        T->Morale,
        *MapName, *GM->GetTimeOfDayString(), *GM->CurrentWeather.Name
    );
    DrawShadowText(Line1, 34.f, 6.f, FLinearColor(0.96f, 0.94f, 0.88f), 1.0f);

    const float SWPct = GM->SuperweaponChargeRatio(PC->PlayerTeam) * 100.f;
    const bool bSWReady = GM->CanFireSuperweapon(PC->PlayerTeam);
    const FString SWStr = bSWReady
        ? FString::Printf(TEXT("SUPERWEAPON READY [U]: %s"), *F->Superweapon.Name)
        : (GM->HasBuilding(PC->PlayerTeam, TEXT("uplink"))
            ? FString::Printf(TEXT("SW: %s (%.0f%%)"), *F->Superweapon.Name, SWPct)
            : FString::Printf(TEXT("SW: %s (Build Strike Center [6])"), *F->Superweapon.Name));

    const FString Line2 = FString::Printf(TEXT("DOCTRINE: %s (%s)   |   HERO: %s   |   %s   |   SEL: %d"),
        *F->PassiveName, *F->Morale.Name, *F->HeroName, *SWStr, PC->Selected.Num());
    DrawShadowText(Line2, 34.f, 26.f, bSWReady ? FLinearColor(1.f, 0.84f, 0.25f) : FLinearColor(0.68f, 0.80f, 0.86f), 0.88f);

    // Top-right MENU button
    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const float MenuW = 104.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("MENU [Esc]"), TEXT(""), BarW - MenuW - 10.f, 8.f, MenuW, 30.f, FVector2D(MX, MY), GM->bInMainMenu, true, FLinearColor(0.85f, 0.68f, 0.24f));
    RegisterClickRect(BarW - MenuW - 10.f, 8.f, MenuW, 30.f, TEXT("MenuToggle"));

    // Status notice toast
    if (PC->StatusMessageTimer > 0.f && !PC->StatusMessage.IsEmpty())
    {
        const float WBox = FMath::Min(BarW - 40.f, 560.f);
        const float XBox = (BarW - WBox) * 0.5f;
        DrawRect(FLinearColor(0.04f, 0.07f, 0.10f, 0.92f), XBox, BarH + 10.f, WBox, 28.f);
        DrawShadowText(PC->StatusMessage, XBox + 14.f, BarH + 17.f, FLinearColor(1.f, 0.88f, 0.38f), 0.98f);
    }

    if (GM->WinnerTeam >= 0)
    {
        const bool bWin = GM->WinnerTeam == PC->PlayerTeam;
        const float BW = 460.f, BH = 76.f;
        const float BX = (BarW - BW) * 0.5f, BY = Canvas->ClipY * 0.34f;
        DrawRect(FLinearColor(0.03f, 0.05f, 0.07f, 0.94f), BX, BY, BW, BH);
        DrawShadowText(bWin ? TEXT("VICTORY — ENEMY COMMAND DESTROYED") : TEXT("DEFEAT — ALL COMMAND STRUCTURES LOST"),
            BX + 28.f, BY + 26.f, bWin ? FLinearColor(0.25f, 1.f, 0.45f) : FLinearColor(1.f, 0.25f, 0.2f), 1.25f);
    }
}

void AWW3HUD::DrawTacticalMinimap()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;

    UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>();
    UWW3FogOfWarSubsystem* FoW = W->GetSubsystem<UWW3FogOfWarSubsystem>();

    TArray<FWW3MinimapBlip> Blips;
    Blips.Reserve(GM->Entities.Num());
    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive()) continue;
        if (E->Team != PC->PlayerTeam && FoW && !FoW->IsLocationVisible(E->GetActorLocation())) continue;
        FWW3MinimapBlip B;
        B.WorldLoc = E->GetActorLocation();
        B.Color = (E->Team == PC->PlayerTeam)
            ? (E->Def.bLeader ? FLinearColor(1.f, 0.88f, 0.2f) : FLinearColor(0.24f, 0.96f, 0.42f))
            : FLinearColor(0.96f, 0.24f, 0.20f);
        B.bBuilding = E->IsBuilding();
        B.bHero = E->Def.bLeader;
        B.SizePx = (E->Def.Category == EWW3Category::Vehicle) ? 3.8f : 2.8f;
        Blips.Add(B);
    }

    Minimap.Draw(Canvas, PC->PlayerTeam, PC->GetCameraFocusWorld(), PC->GetCurrentArmLength(), Terr, FoW, Blips);
}

void AWW3HUD::DrawBottomCommandBar()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;

    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    if (!F || !T) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const float LeftX = Minimap.RectPos.X + Minimap.RectSize.X + 14.f;
    const float BarW = FMath::Max(420.f, Canvas->ClipX - LeftX - 14.f);
    const float BarH = 104.f;
    const float Y0 = Canvas->ClipY - BarH - 12.f;

    DrawRect(FLinearColor(0.03f, 0.045f, 0.06f, 0.90f), LeftX, Y0, BarW, BarH);
    DrawLine(LeftX, Y0, LeftX + BarW, Y0, FLinearColor(0.42f, 0.52f, 0.58f, 0.85f), 1.5f);

    // Row 1: 8 clickable build/train slots
    const int32 NumSlots = 8;
    const float BtnGap = 5.f;
    const float BtnW = FMath::Clamp((BarW - 20.f - BtnGap * (NumSlots - 1)) / NumSlots, 78.f, 155.f);
    const float BtnH = 44.f;
    const float Row1Y = Y0 + 8.f;

    if (AWW3Entity* Bld = PC->GetPrimarySelectedBuilding())
    {
        const int32 ShowN = FMath::Min(Bld->Def.Produces.Num(), NumSlots);
        for (int32 i = 0; i < ShowN; ++i)
        {
            const FName UK = Bld->Def.Produces[i];
            const FWW3EntityDef* U = F->Units.Find(UK);
            const FString Lbl = FString::Printf(TEXT("[%d] %s"), i + 1, U ? *U->Name.Left(14) : *UK.ToString());
            const FString Sub = U ? FString::Printf(TEXT("$%d"), U->CostFunds) : TEXT("");
            const bool bCan = U && (T->Funds >= U->CostFunds * F->CostMod);
            const float BX = LeftX + 10.f + i * (BtnW + BtnGap);
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, Sub, BX, Row1Y, BtnW, BtnH, MousePos, false, bCan, F->Color);
            RegisterClickRect(BX, Row1Y, BtnW, BtnH, TEXT("Slot"), i);
        }
    }
    else
    {
        const TArray<FName> Palette = PC->GetDozerBuildPalette();
        for (int32 i = 0; i < FMath::Min(Palette.Num(), NumSlots); ++i)
        {
            const FWW3EntityDef* D = F->Buildings.Find(Palette[i]);
            if (!D) continue;
            const bool bCan = GM->CanBuild(PC->PlayerTeam, Palette[i]);
            const FString Lbl = FString::Printf(TEXT("[%d] %s"), i + 1, *D->Name.Left(13));
            const FString Sub = FString::Printf(TEXT("$%d"), D->CostFunds);
            const float BX = LeftX + 10.f + i * (BtnW + BtnGap);
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, Sub, BX, Row1Y, BtnW, BtnH, MousePos, PC->PendingBuildingKey == Palette[i], bCan, F->Color);
            RegisterClickRect(BX, Row1Y, BtnW, BtnH, TEXT("Slot"), i);
        }
    }

    // Row 2: CoH3 Tactical Abilities (Dig In [I], Leader [E], General Power [G], Superweapon [U], Supply Overlay [L], Upgrade [1st unresearched])
    const float Row2Y = Row1Y + BtnH + 7.f;
    const float AbH = 36.f;
    float CurX = LeftX + 10.f;
    auto AddAbilityBtn = [&](const FString& Label, const FString& Sub, float W, bool bHi, bool bEn, const FLinearColor& Acc, FName Act, int32 Param = 0)
    {
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Label, Sub, CurX, Row2Y, W, AbH, MousePos, bHi, bEn, Acc);
        RegisterClickRect(CurX, Row2Y, W, AbH, Act, Param);
        CurX += W + 6.f;
    };

    AddAbilityBtn(TEXT("[I] DIG IN"), TEXT("Dugout Cover"), 118.f, false, PC->Selected.Num() > 0, FLinearColor(0.28f, 0.78f, 0.98f), TEXT("DigIn"));
    AddAbilityBtn(TEXT("[E] LEADER"), T->LeaderAbilityCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->LeaderAbilityCooldown) : TEXT("READY"), 118.f, false, T->LeaderAbilityCooldown <= 0.f, FLinearColor(0.95f, 0.78f, 0.22f), TEXT("Leader"));
    AddAbilityBtn(TEXT("[G] BARRAGE"), T->GeneralPowerCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->GeneralPowerCooldown) : TEXT("READY"), 126.f, PC->CommandMode == EWW3CommandMode::TargetGeneralPower, T->GeneralPowerCooldown <= 0.f, FLinearColor(0.96f, 0.44f, 0.16f), TEXT("GenPower"));
    AddAbilityBtn(TEXT("[U] STRIKE"), GM->CanFireSuperweapon(PC->PlayerTeam) ? TEXT("LAUNCH") : FString::Printf(TEXT("%.0f%%"), GM->SuperweaponChargeRatio(PC->PlayerTeam) * 100.f), 124.f, PC->CommandMode == EWW3CommandMode::TargetSuperweapon, GM->CanFireSuperweapon(PC->PlayerTeam), FLinearColor(0.96f, 0.18f, 0.16f), TEXT("Superweapon"));
    AddAbilityBtn(TEXT("[L] SUPPLY"), PC->bShowSupplyOverlay ? TEXT("VISIBLE") : TEXT("HIDDEN"), 108.f, PC->bShowSupplyOverlay, true, FLinearColor(0.22f, 0.88f, 0.42f), TEXT("Supply"));

    // Next available faction upgrade button
    for (int32 ui = 0; ui < F->Upgrades.Num(); ++ui)
    {
        if (!T->HasUpgrade(F->Upgrades[ui].Key))
        {
            const FWW3UpgradeDef& Upg = F->Upgrades[ui];
            AddAbilityBtn(FString::Printf(TEXT("UPG: %s"), *Upg.Name.Left(15)), FString::Printf(TEXT("$%d"), Upg.CostFunds), 178.f, false, T->Funds >= Upg.CostFunds, FLinearColor(0.55f, 0.72f, 0.98f), TEXT("Upgrade"), ui);
            break;
        }
    }
}

void AWW3HUD::DrawUnitBars()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    UWW3FogOfWarSubsystem* FoW = W ? W->GetSubsystem<UWW3FogOfWarSubsystem>() : nullptr;
    if (!GM || !PC) return;

    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive()) continue;
        if (E->Team != PC->PlayerTeam && FoW && !FoW->IsLocationVisible(E->GetActorLocation())) continue;

        const FVector Anchor(E->GetActorLocation().X, E->GetActorLocation().Y, E->GetTopZ() + 40.f);
        const FVector Proj = Project(Anchor);
        if (Proj.Z <= 0.f || Proj.X < -80.f || Proj.X > Canvas->ClipX + 80.f || Proj.Y < 50.f || Proj.Y > Canvas->ClipY - 120.f) continue;

        const float BW = E->IsBuilding() ? 70.f : 48.f;
        const float HpH = 5.f, MorH = 3.f;
        const float X0 = Proj.X - BW * 0.5f;
        const float Y0 = Proj.Y - (HpH + MorH + 6.f);

        DrawRect(FLinearColor(0.04f, 0.04f, 0.05f, 0.84f), X0 - 1.f, Y0 - 1.f, BW + 2.f, HpH + MorH + 7.f);

        const float HpR = E->GetHealthRatio();
        const FLinearColor HpCol = HpR > 0.6f ? FLinearColor(0.18f, 0.88f, 0.28f, 0.96f)
            : (HpR > 0.3f ? FLinearColor(0.96f, 0.78f, 0.14f, 0.96f) : FLinearColor(0.95f, 0.18f, 0.14f, 0.96f));
        DrawRect(HpCol, X0, Y0, BW * HpR, HpH);

        const float SubR = E->IsBuilding() ? (E->bConstructed ? 1.f : E->BuildProgress) : E->GetMoraleRatio();
        const FLinearColor SubCol = E->IsBuilding()
            ? (E->bConstructed ? FLinearColor(0.30f, 0.75f, 0.95f, 0.85f) : FLinearColor(0.95f, 0.68f, 0.12f, 0.95f))
            : (E->IsPinned() ? FLinearColor(0.95f, 0.2f, 0.2f, 0.95f)
                : (E->IsSuppressed() ? FLinearColor(0.95f, 0.65f, 0.15f, 0.95f) : FLinearColor(0.25f, 0.75f, 1.f, 0.92f)));
        DrawRect(SubCol, X0, Y0 + HpH + 1.f, BW * SubR, MorH);

        // Ammo supply bar for mobile combat units (Battle mode)
        if (!E->IsBuilding() && E->MaxAmmo > 0.f && GM->MatchMode != EWW3MatchMode::TestRange)
        {
            FWW3TacticalHUDHelper::DrawAmmoDots(Canvas, X0, Y0 + HpH + MorH + 2.f, BW, E->GetAmmoRatio(), E->bInSupplyArea);
        }

        // CoH3 Directional Cover Shield (Yellow Light / Green Heavy / Cyan Dugout) + Suppression badge
        if (E->CurrentCover != EWW3CoverLevel::None)
        {
            FWW3TacticalHUDHelper::DrawCoverBadge(Canvas, X0 - 11.f, Y0 - 2.f, E->CurrentCover);
        }
        const EWW3SuppressionState SupSt = E->GetSuppressionState();
        if (SupSt != EWW3SuppressionState::None)
        {
            FWW3TacticalHUDHelper::DrawSuppressionBadge(Canvas, Proj.X, Y0 - 16.f, SupSt);
        }

        if (E->bSelected)
        {
            DrawLine(X0 - 1.f, Y0 + HpH + MorH + 6.f, X0 + BW + 1.f, Y0 + HpH + MorH + 6.f, FLinearColor(0.25f, 1.f, 0.45f), 1.5f);
            DrawShadowText(E->Def.Name, X0, Y0 - (SupSt != EWW3SuppressionState::None ? 29.f : 15.f), FLinearColor(0.96f, 0.96f, 0.92f), 0.78f);
        }
    }
}

void AWW3HUD::DrawMarqueeAndMarkers()
{
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!PC) return;

    if (PC->bIsBoxSelecting)
    {
        const float X = FMath::Min(PC->BoxStart.X, PC->BoxCurrent.X);
        const float Y = FMath::Min(PC->BoxStart.Y, PC->BoxCurrent.Y);
        const float W = FMath::Abs(PC->BoxCurrent.X - PC->BoxStart.X);
        const float H = FMath::Abs(PC->BoxCurrent.Y - PC->BoxStart.Y);
        DrawRect(FLinearColor(0.15f, 0.85f, 0.30f, 0.14f), X, Y, W, H);
        const FLinearColor Border(0.20f, 1.0f, 0.38f, 0.92f);
        DrawLine(X, Y, X + W, Y, Border, 2.f);
        DrawLine(X + W, Y, X + W, Y + H, Border, 2.f);
        DrawLine(X + W, Y + H, X, Y + H, Border, 2.f);
        DrawLine(X, Y + H, X, Y, Border, 2.f);
    }

    // CoH3 Right-drag infantry line formation preview
    if (PC->bRightDraggingLine && FVector::Dist2D(PC->RightDragStartWorld, PC->RightDragEndWorld) >= 320.f)
    {
        FVector2D S0, S1;
        if (PC->ProjectWorldLocationToScreen(PC->RightDragStartWorld, S0, true) &&
            PC->ProjectWorldLocationToScreen(PC->RightDragEndWorld, S1, true))
        {
            DrawLine(S0.X, S0.Y, S1.X, S1.Y, FLinearColor(0.25f, 0.95f, 0.45f, 0.92f), 2.5f);
        }
    }

    if (PC->OrderMarkerTimer > 0.f)
    {
        FVector2D S;
        if (PC->ProjectWorldLocationToScreen(PC->LastOrderWorld, S, true))
        {
            const FLinearColor Col = PC->bLastOrderAttack ? FLinearColor(1.f, 0.25f, 0.2f, 0.95f) : FLinearColor(0.2f, 1.f, 0.4f, 0.95f);
            const float R = 10.f + (1.25f - PC->OrderMarkerTimer) * 8.f;
            DrawLine(S.X - R, S.Y, S.X + R, S.Y, Col, 2.f);
            DrawLine(S.X, S.Y - R, S.X, S.Y + R, Col, 2.f);
        }
    }

    if (PC->CommandMode == EWW3CommandMode::TargetSuperweapon || PC->CommandMode == EWW3CommandMode::TargetGeneralPower)
    {
        float MX = 0.f, MY = 0.f;
        if (PC->GetMousePosition(MX, MY))
        {
            const bool bSW = (PC->CommandMode == EWW3CommandMode::TargetSuperweapon);
            const FLinearColor Col = bSW ? FLinearColor(1.f, 0.22f, 0.12f, 0.96f) : FLinearColor(1.f, 0.65f, 0.14f, 0.96f);
            const float R = bSW ? 30.f : 22.f;
            DrawLine(MX - R, MY, MX + R, MY, Col, 2.f);
            DrawLine(MX, MY - R, MX, MY + R, Col, 2.f);
            DrawShadowText(bSW ? TEXT("RMB: LAUNCH SUPERWEAPON") : TEXT("RMB: CALL BARRAGE"), MX + 34.f, MY - 8.f, Col, 0.95f);
        }
    }
}

void AWW3HUD::DrawMainMenuOverlay()
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    // Translucent backdrop over live 3D battlefield
    DrawRect(FLinearColor(0.02f, 0.03f, 0.04f, 0.62f), 0.f, 0.f, Canvas->ClipX, Canvas->ClipY);

    const float PanelW = (MenuSubPage == 1) ? 740.f : 360.f;
    const float PanelH = (MenuSubPage == 1) ? 540.f : 390.f;
    const float PX = (Canvas->ClipX - PanelW) * 0.5f;
    const float PY = (Canvas->ClipY - PanelH) * 0.5f;

    DrawRect(FLinearColor(0.04f, 0.055f, 0.075f, 0.96f), PX, PY, PanelW, PanelH);
    DrawLine(PX, PY, PX + PanelW, PY, FLinearColor(0.84f, 0.68f, 0.24f, 1.f), 2.5f);

    DrawShadowText(TEXT("WORLD WAR 3  //  UE 5.8 TACTICAL RTS"), PX + 22.f, PY + 18.f, FLinearColor(0.95f, 0.90f, 0.72f), 1.35f);
    DrawShadowText(FString::Printf(TEXT("%d Playable Nations  |  %d Battle Maps  |  Supply Lines & CoH3 Cover"), GM->FactionOrder.Num(), GM->Maps.Num()),
        PX + 22.f, PY + 44.f, FLinearColor(0.64f, 0.76f, 0.82f), 0.88f);

    if (MenuSubPage == 0)
    {
        // Standing WW3 Menu Structure: Play · Test Range · Resume
        float Y = PY + 84.f;
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("PLAY  —  BATTLE SETUP"), TEXT("Choose Nation (22+), Enemy & Map (53)"), PX + 24.f, Y, PanelW - 48.f, 54.f, MousePos, false, true, FLinearColor(0.86f, 0.68f, 0.22f));
        RegisterClickRect(PX + 24.f, Y, PanelW - 48.f, 54.f, TEXT("MenuSetup"));
        Y += 68.f;

        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("TEST RANGE"), TEXT("Unlimited Ammo, Full Vision, Live Weapons Sandbox"), PX + 24.f, Y, PanelW - 48.f, 54.f, MousePos, false, true, FLinearColor(0.28f, 0.78f, 0.96f));
        RegisterClickRect(PX + 24.f, Y, PanelW - 48.f, 54.f, TEXT("StartTestRange"));
        Y += 68.f;

        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("RESUME CURRENT BATTLE"), TEXT("Return to live command [Esc]"), PX + 24.f, Y, PanelW - 48.f, 50.f, MousePos, false, true, FLinearColor(0.22f, 0.86f, 0.40f));
        RegisterClickRect(PX + 24.f, Y, PanelW - 48.f, 50.f, TEXT("MenuResume"));
    }
    else
    {
        // Sub-page 1: Full 22+ Faction & 53 Map Skirmish Setup
        DrawShadowText(TEXT("YOUR NATION:"), PX + 22.f, PY + 76.f, FLinearColor(0.9f, 0.92f, 0.94f), 0.95f);
        const int32 Cols = 6;
        const float CellW = 110.f, CellH = 30.f;
        for (int32 i = 0; i < GM->FactionOrder.Num(); ++i)
        {
            const FName FK = GM->FactionOrder[i];
            const FWW3FactionDef* FD = GM->GetFaction(FK);
            const float CX = PX + 22.f + (i % Cols) * (CellW + 6.f);
            const float CY = PY + 98.f + (i / Cols) * (CellH + 5.f);
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, FK.ToString(), FD ? FD->Name.Left(10) : TEXT(""), CX, CY, CellW, CellH, MousePos, GM->PlayerFaction == FK, true, FD ? FD->Color : FLinearColor::Gray);
            RegisterClickRect(CX, CY, CellW, CellH, TEXT("PickPlayerFac"), i);
        }

        const float EnemyY = PY + 248.f;
        DrawShadowText(TEXT("OPPONENT NATION:"), PX + 22.f, EnemyY, FLinearColor(0.96f, 0.72f, 0.70f), 0.95f);
        for (int32 i = 0; i < GM->FactionOrder.Num(); ++i)
        {
            const FName FK = GM->FactionOrder[i];
            const FWW3FactionDef* FD = GM->GetFaction(FK);
            const float CX = PX + 22.f + (i % Cols) * (CellW + 6.f);
            const float CY = EnemyY + 22.f + (i / Cols) * (CellH + 5.f);
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, FK.ToString(), FD ? FD->Name.Left(10) : TEXT(""), CX, CY, CellW, CellH, MousePos, GM->EnemyFaction == FK, true, FD ? FD->Color : FLinearColor::Gray);
            RegisterClickRect(CX, CY, CellW, CellH, TEXT("PickEnemyFac"), i);
        }

        // Map selector row
        const float MapY = PY + 416.f;
        const FWW3MapDef* CurMap = GM->GetCurrentMap();
        const FString MapLabel = CurMap ? FString::Printf(TEXT("MAP (%d/%d): %s  [%s]"), GM->SelectedMapIndex + 1, GM->Maps.Num(), *CurMap->Name, *CurMap->Theme.ToString()) : TEXT("MAP: Default");
        DrawShadowText(MapLabel, PX + 22.f, MapY + 8.f, FLinearColor(0.95f, 0.92f, 0.80f), 1.0f);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("< PREV"), TEXT(""), PX + PanelW - 210.f, MapY, 90.f, 34.f, MousePos, false, true, FLinearColor(0.5f, 0.6f, 0.7f));
        RegisterClickRect(PX + PanelW - 210.f, MapY, 90.f, 34.f, TEXT("PrevMap"));
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("NEXT >"), TEXT(""), PX + PanelW - 112.f, MapY, 90.f, 34.f, MousePos, false, true, FLinearColor(0.5f, 0.6f, 0.7f));
        RegisterClickRect(PX + PanelW - 112.f, MapY, 90.f, 34.f, TEXT("NextMap"));

        // Bottom Launch / Back buttons
        const float FootY = PY + PanelH - 64.f;
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("< BACK"), TEXT(""), PX + 22.f, FootY, 130.f, 44.f, MousePos, false, true, FLinearColor(0.5f, 0.5f, 0.55f));
        RegisterClickRect(PX + 22.f, FootY, 130.f, 44.f, TEXT("MenuBack"));
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("LAUNCH BATTLE"), TEXT("Start Skirmish Match"), PX + PanelW - 260.f, FootY, 238.f, 44.f, MousePos, true, true, FLinearColor(0.22f, 0.90f, 0.42f));
        RegisterClickRect(PX + PanelW - 260.f, FootY, 238.f, 44.f, TEXT("StartBattle"));
    }
}
