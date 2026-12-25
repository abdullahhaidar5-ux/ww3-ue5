#include "WW3HUD.h"
#include "WW3GameMode.h"
#include "WW3PlayerController.h"
#include "WW3Entity.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

void AWW3HUD::DrawHUD()
{
    Super::DrawHUD();
    if (!Canvas) return;

    DrawUnitBars();
    DrawMarqueeAndMarkers();
    DrawTopBar();
    DrawBottomCommandBar();
}

void AWW3HUD::DrawShadowText(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale)
{
    UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
    if (!Font || !Canvas) return;
    FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Text), Font, Color);
    Item.Scale = FVector2D(Scale, Scale);
    Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.9f));
    Canvas->DrawItem(Item);
}

void AWW3HUD::DrawTopBar()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;

    const float BarW = Canvas->ClipX;
    const float BarH = 44.f;
    DrawRect(FLinearColor(0.03f, 0.05f, 0.07f, 0.90f), 0.f, 0.f, BarW, BarH);
    DrawLine(0.f, BarH, BarW, BarH, FLinearColor(0.75f, 0.60f, 0.24f, 0.85f), 1.5f);

    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    if (!T || !F) return;

    // Faction color swatch
    DrawRect(F->Color, 10.f, 8.f, 18.f, 28.f);

    const FString Line1 = FString::Printf(
        TEXT("%s  [%s]   |   FUNDS: $%d   |   POWER: %d/%d%s   |   MORALE: %.0f%%   |   TIME: %s (%s)   |   SELECTED: %d"),
        *F->Name,
        *F->HeroName,
        FMath::FloorToInt(T->Funds),
        T->PowerMade,
        T->PowerUsed,
        T->HasLowPower() ? TEXT(" LOW!") : TEXT(""),
        T->Morale,
        *GM->GetTimeOfDayString(),
        *GM->CurrentWeather.Name,
        PC->Selected.Num()
    );
    DrawShadowText(Line1, 38.f, 6.f, FLinearColor(0.95f, 0.94f, 0.88f), 1.05f);

    // Second line: passive doctrine + superweapon status
    const float SWPct = GM->SuperweaponChargeRatio(PC->PlayerTeam) * 100.f;
    const bool bSWReady = GM->CanFireSuperweapon(PC->PlayerTeam);
    const FString SWStr = bSWReady
        ? FString::Printf(TEXT("SUPERWEAPON READY [U]: %s"), *F->Superweapon.Name)
        : (GM->HasBuilding(PC->PlayerTeam, TEXT("uplink"))
            ? FString::Printf(TEXT("SUPERWEAPON: %s (%.0f%%)"), *F->Superweapon.Name, SWPct)
            : FString::Printf(TEXT("SUPERWEAPON: %s (Build Strike Center [6])"), *F->Superweapon.Name));

    const FString Line2 = FString::Printf(TEXT("DOCTRINE: %s  (%s)   |   %s"),
        *F->PassiveName, *F->Morale.Name, *SWStr);
    DrawShadowText(Line2, 38.f, 24.f, bSWReady ? FLinearColor(1.f, 0.82f, 0.25f) : FLinearColor(0.66f, 0.78f, 0.84f), 0.92f);

    // Status notice toast
    if (PC->StatusMessageTimer > 0.f && !PC->StatusMessage.IsEmpty())
    {
        const float WBox = FMath::Min(BarW - 40.f, 520.f);
        const float XBox = (BarW - WBox) * 0.5f;
        DrawRect(FLinearColor(0.05f, 0.08f, 0.11f, 0.92f), XBox, BarH + 10.f, WBox, 28.f);
        DrawShadowText(PC->StatusMessage, XBox + 14.f, BarH + 17.f, FLinearColor(1.f, 0.88f, 0.4f), 1.0f);
    }

    // Victory / Defeat banner
    if (GM->WinnerTeam >= 0)
    {
        const bool bWin = GM->WinnerTeam == PC->PlayerTeam;
        const float BW = 420.f, BH = 72.f;
        const float BX = (BarW - BW) * 0.5f, BY = Canvas->ClipY * 0.35f;
        DrawRect(FLinearColor(0.04f, 0.06f, 0.08f, 0.94f), BX, BY, BW, BH);
        DrawShadowText(bWin ? TEXT("VICTORY — ENEMY FORCES DEFEATED") : TEXT("DEFEAT — COMMAND HQ LOST"),
            BX + 36.f, BY + 26.f, bWin ? FLinearColor(0.25f, 1.f, 0.45f) : FLinearColor(1.f, 0.25f, 0.2f), 1.3f);
    }
}

void AWW3HUD::DrawBottomCommandBar()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;

    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    if (!F) return;

    const float BarW = Canvas->ClipX;
    const float BarH = 54.f;
    const float Y0 = Canvas->ClipY - BarH;
    DrawRect(FLinearColor(0.03f, 0.05f, 0.07f, 0.88f), 0.f, Y0, BarW, BarH);
    DrawLine(0.f, Y0, BarW, Y0, FLinearColor(0.35f, 0.45f, 0.52f, 0.8f), 1.5f);

    FString SlotLine;
    if (AWW3Entity* Bld = PC->GetPrimarySelectedBuilding())
    {
        SlotLine = FString::Printf(TEXT("TRAIN AT %s:  "), *Bld->Def.Name.ToUpper());
        const int32 MaxShow = FMath::Min(Bld->Def.Produces.Num(), 8);
        for (int32 i = 0; i < MaxShow; ++i)
        {
            const FName UK = Bld->Def.Produces[i];
            const FWW3EntityDef* U = F->Units.Find(UK);
            SlotLine += FString::Printf(TEXT("[%d] %s ($%d)   "), i + 1, U ? *U->Name : *UK.ToString(), U ? U->CostFunds : 0);
        }
        if (Bld->Queue.Num() > 0)
        {
            SlotLine += FString::Printf(TEXT("| QUEUE: %d (%.0fs)"), Bld->Queue.Num(), Bld->Queue[0].Remaining);
        }
    }
    else
    {
        SlotLine = TEXT("DOZER BUILD:  ");
        const TArray<FName> Palette = PC->GetDozerBuildPalette();
        for (int32 i = 0; i < Palette.Num(); ++i)
        {
            const FWW3EntityDef* D = F->Buildings.Find(Palette[i]);
            if (!D) continue;
            SlotLine += FString::Printf(TEXT("[%d] %s ($%d)   "), i + 1, *D->Name, D->CostFunds);
        }
    }

    DrawShadowText(SlotLine, 14.f, Y0 + 8.f, FLinearColor(0.95f, 0.93f, 0.85f), 0.95f);
    DrawShadowText(TEXT("LMB/Drag: Select  |  RMB: Move/Attack  |  WASD/Edge: Pan  |  Wheel: Zoom  |  Q/E/MMB: 360 Rotate  |  Home: North  |  H: HQ  |  U: Superweapon  |  Ctrl+A: Army  |  X: Stop"),
        14.f, Y0 + 30.f, FLinearColor(0.58f, 0.72f, 0.78f), 0.88f);
}

void AWW3HUD::DrawUnitBars()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    if (!GM) return;

    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive()) continue;

        const FVector Anchor(E->GetActorLocation().X, E->GetActorLocation().Y, E->GetTopZ() + 45.f);
        const FVector Proj = Project(Anchor);
        if (Proj.Z <= 0.f || Proj.X < -80.f || Proj.X > Canvas->ClipX + 80.f || Proj.Y < 46.f || Proj.Y > Canvas->ClipY - 56.f)
        {
            continue;
        }

        const float BW = E->IsBuilding() ? 72.f : 48.f;
        const float HpH = 5.f;
        const float MorH = 3.f;
        const float X0 = Proj.X - BW * 0.5f;
        const float Y0 = Proj.Y - (HpH + MorH + 4.f);

        // Background
        DrawRect(FLinearColor(0.04f, 0.04f, 0.05f, 0.82f), X0 - 1.f, Y0 - 1.f, BW + 2.f, HpH + MorH + 4.f);

        // Health bar
        const float HpR = E->GetHealthRatio();
        FLinearColor HpCol = HpR > 0.6f ? FLinearColor(0.18f, 0.88f, 0.28f, 0.95f)
            : (HpR > 0.3f ? FLinearColor(0.96f, 0.78f, 0.14f, 0.95f) : FLinearColor(0.95f, 0.18f, 0.14f, 0.95f));
        DrawRect(HpCol, X0, Y0, BW * HpR, HpH);

        // Morale bar (for units) or Build Progress bar (for constructing buildings)
        const float SubR = E->IsBuilding() ? (E->bConstructed ? 1.f : E->BuildProgress) : E->GetMoraleRatio();
        const FLinearColor SubCol = E->IsBuilding()
            ? (E->bConstructed ? FLinearColor(0.30f, 0.75f, 0.95f, 0.85f) : FLinearColor(0.95f, 0.68f, 0.12f, 0.95f))
            : (E->IsPinned() ? FLinearColor(0.95f, 0.2f, 0.2f, 0.95f)
                : (E->IsSuppressed() ? FLinearColor(0.95f, 0.65f, 0.15f, 0.95f) : FLinearColor(0.25f, 0.75f, 1.f, 0.92f)));
        DrawRect(SubCol, X0, Y0 + HpH + 1.f, BW * SubR, MorH);

        if (E->bSelected)
        {
            DrawLine(X0 - 1.f, Y0 + HpH + MorH + 3.f, X0 + BW + 1.f, Y0 + HpH + MorH + 3.f, FLinearColor(0.25f, 1.f, 0.45f), 1.5f);
            DrawShadowText(E->Def.Name, X0, Y0 - 14.f, FLinearColor(0.95f, 0.95f, 0.9f), 0.78f);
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

    if (PC->CommandMode == EWW3CommandMode::TargetSuperweapon)
    {
        float MX = 0.f, MY = 0.f;
        if (PC->GetMousePosition(MX, MY))
        {
            const FLinearColor Col(1.f, 0.25f, 0.12f, 0.95f);
            const float R = 26.f;
            DrawLine(MX - R, MY, MX + R, MY, Col, 2.f);
            DrawLine(MX, MY - R, MX, MY + R, Col, 2.f);
            DrawLine(MX - R, MY - R, MX + R, MY - R, Col, 1.5f);
            DrawLine(MX + R, MY - R, MX + R, MY + R, Col, 1.5f);
            DrawLine(MX + R, MY + R, MX - R, MY + R, Col, 1.5f);
            DrawLine(MX - R, MY + R, MX - R, MY - R, Col, 1.5f);
            DrawShadowText(TEXT("TARGET SUPERWEAPON"), MX + 32.f, MY - 8.f, Col, 0.95f);
        }
    }
}
