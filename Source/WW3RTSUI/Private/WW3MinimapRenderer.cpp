#include "WW3MinimapRenderer.h"
#include "WW3TerritorySubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"

void FWW3MinimapRenderer::ComputeRect(float ViewportW, float ViewportH)
{
    const float Dim = FMath::Clamp(ViewportH * 0.24f, 190.f, 260.f);
    RectSize = FVector2D(Dim, Dim);
    RectPos  = FVector2D(14.f, ViewportH - Dim - 14.f);
}

bool FWW3MinimapRenderer::ScreenToWorld(const FVector2D& ScreenPt, FVector& OutWorld) const
{
    if (ScreenPt.X < RectPos.X || ScreenPt.X > RectPos.X + RectSize.X ||
        ScreenPt.Y < RectPos.Y || ScreenPt.Y > RectPos.Y + RectSize.Y)
    {
        return false;
    }
    const float U = (ScreenPt.X - RectPos.X) / FMath::Max(1.f, RectSize.X);
    const float V = (ScreenPt.Y - RectPos.Y) / FMath::Max(1.f, RectSize.Y);
    OutWorld.X = (U - 0.5f) * WorldExtentUU;
    OutWorld.Y = (V - 0.5f) * WorldExtentUU;
    OutWorld.Z = 0.f;
    return true;
}

FVector2D FWW3MinimapRenderer::WorldToMinimap(const FVector& WorldLoc) const
{
    const float U = FMath::Clamp((WorldLoc.X / WorldExtentUU) + 0.5f, 0.f, 1.f);
    const float V = FMath::Clamp((WorldLoc.Y / WorldExtentUU) + 0.5f, 0.f, 1.f);
    return FVector2D(RectPos.X + U * RectSize.X, RectPos.Y + V * RectSize.Y);
}

static void DrawMinimapBox(UCanvas* Canvas, float X, float Y, float W, float H, const FLinearColor& C)
{
    FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), C);
    Tile.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Tile);
}

static void DrawMinimapLine(UCanvas* Canvas, const FVector2D& A, const FVector2D& B, const FLinearColor& C, float Thickness = 1.5f)
{
    FCanvasLineItem Line(A, B);
    Line.SetColor(C);
    Line.LineThickness = Thickness;
    Canvas->DrawItem(Line);
}

void FWW3MinimapRenderer::Draw(UCanvas* Canvas, int32 PlayerTeam, const FVector& CameraFocusWorld, float CameraArmLength,
                               const UWW3TerritorySubsystem* Territory, const UWW3FogOfWarSubsystem* FoW,
                               const TArray<FWW3MinimapBlip>& Blips) const
{
    if (!Canvas) return;

    // 1. Tactical frame & terrain backdrop
    DrawMinimapBox(Canvas, RectPos.X - 3.f, RectPos.Y - 3.f, RectSize.X + 6.f, RectSize.Y + 6.f, FLinearColor(0.06f, 0.08f, 0.10f, 0.94f));
    DrawMinimapBox(Canvas, RectPos.X, RectPos.Y, RectSize.X, RectSize.Y, FLinearColor(0.18f, 0.17f, 0.14f, 0.92f));

    // Subtle grid lines (4x4 tactical sectors)
    const FLinearColor GridCol(0.32f, 0.34f, 0.30f, 0.25f);
    for (int32 i = 1; i < 4; ++i)
    {
        const float F = i / 4.f;
        DrawMinimapLine(Canvas, FVector2D(RectPos.X + RectSize.X * F, RectPos.Y), FVector2D(RectPos.X + RectSize.X * F, RectPos.Y + RectSize.Y), GridCol, 1.f);
        DrawMinimapLine(Canvas, FVector2D(RectPos.X, RectPos.Y + RectSize.Y * F), FVector2D(RectPos.X + RectSize.X, RectPos.Y + RectSize.Y * F), GridCol, 1.f);
    }

    // 2. Fog of War coarse overlay (16x16 sampled from 128x128 grid for 60fps performance)
    if (FoW && !FoW->bFogDisabled)
    {
        const TArray<uint8>& Grid = FoW->GetGridData();
        if (Grid.Num() == UWW3FogOfWarSubsystem::GridSize * UWW3FogOfWarSubsystem::GridSize)
        {
            constexpr int32 Step = 4; // 32x32 tiles
            const float TileW = RectSize.X / (UWW3FogOfWarSubsystem::GridSize / Step);
            const float TileH = RectSize.Y / (UWW3FogOfWarSubsystem::GridSize / Step);
            for (int32 gy = 0; gy < UWW3FogOfWarSubsystem::GridSize; gy += Step)
            {
                for (int32 gx = 0; gx < UWW3FogOfWarSubsystem::GridSize; gx += Step)
                {
                    const uint8 St = Grid[gy * UWW3FogOfWarSubsystem::GridSize + gx];
                    if (St == static_cast<uint8>(EWW3FoWState::Visible)) continue;
                    const float Alpha = (St == static_cast<uint8>(EWW3FoWState::Explored)) ? 0.32f : 0.64f;
                    DrawMinimapBox(Canvas,
                        RectPos.X + (gx / Step) * TileW,
                        RectPos.Y + (gy / Step) * TileH,
                        TileW + 0.5f, TileH + 0.5f,
                        FLinearColor(0.02f, 0.03f, 0.04f, Alpha));
                }
            }
        }
    }

    // 3. Road supply lines (Green = player supplied, Red = enemy supplied, Gray = neutral, Orange = crater cut)
    if (Territory)
    {
        const TArray<FWW3SupplyNode>& Nodes = Territory->GetRoadNodes();
        for (int32 i = 0; i < Nodes.Num(); ++i)
        {
            const FVector2D PA = WorldToMinimap(Nodes[i].Location);
            for (int32 Nb : Nodes[i].Neighbors)
            {
                if (Nb <= i || !Nodes.IsValidIndex(Nb)) continue;
                const FVector2D PB = WorldToMinimap(Nodes[Nb].Location);
                const bool bCut = Territory->IsEdgeCutByCrater(i, Nb);
                const bool bPlySup = Territory->IsNodeSuppliedForTeam(PlayerTeam, i) && Territory->IsNodeSuppliedForTeam(PlayerTeam, Nb);
                const bool bEneSup = Territory->IsNodeSuppliedForTeam(1 - PlayerTeam, i) && Territory->IsNodeSuppliedForTeam(1 - PlayerTeam, Nb);

                FLinearColor RoadCol(0.55f, 0.55f, 0.52f, 0.72f);
                if (bCut)         RoadCol = FLinearColor(0.95f, 0.45f, 0.10f, 0.90f);
                else if (bPlySup) RoadCol = FLinearColor(0.22f, 0.88f, 0.38f, 0.88f);
                else if (bEneSup) RoadCol = FLinearColor(0.90f, 0.25f, 0.22f, 0.82f);

                DrawMinimapLine(Canvas, PA, PB, RoadCol, bCut ? 1.5f : 2.2f);
            }
        }

        // Capturable structures (diamonds / squares)
        for (const FWW3CapturableRecord& Site : Territory->GetCapturables())
        {
            if (Site.bDestroyed) continue;
            const FVector2D P = WorldToMinimap(Site.Location);
            FLinearColor SC(0.95f, 0.86f, 0.35f, 1.f);
            if (Site.OwnerTeam == PlayerTeam) SC = FLinearColor(0.25f, 0.95f, 0.45f, 1.f);
            else if (Site.OwnerTeam >= 0)     SC = FLinearColor(0.95f, 0.30f, 0.25f, 1.f);
            DrawMinimapBox(Canvas, P.X - 4.f, P.Y - 4.f, 8.f, 8.f, FLinearColor::Black);
            DrawMinimapBox(Canvas, P.X - 3.f, P.Y - 3.f, 6.f, 6.f, SC);
        }

        // Craters cutting roads
        for (const FWW3Crater& Cr : Territory->GetCraters())
        {
            const FVector2D P = WorldToMinimap(Cr.Location);
            DrawMinimapBox(Canvas, P.X - 2.5f, P.Y - 2.5f, 5.f, 5.f, FLinearColor(1.f, 0.55f, 0.1f, 0.95f));
        }
    }

    // 4. Unit & building blips
    for (const FWW3MinimapBlip& B : Blips)
    {
        const FVector2D P = WorldToMinimap(B.WorldLoc);
        const float S = B.bHero ? 6.f : (B.bBuilding ? 5.f : FMath::Max(2.5f, B.SizePx));
        DrawMinimapBox(Canvas, P.X - S * 0.5f, P.Y - S * 0.5f, S, S, B.Color);
    }

    // 5. Camera view rectangle
    const FVector2D CamPt = WorldToMinimap(CameraFocusWorld);
    const float HalfW = FMath::Clamp((CameraArmLength * 0.70f / WorldExtentUU) * RectSize.X, 12.f, RectSize.X * 0.45f);
    const float HalfH = HalfW * 0.60f;
    const FVector2D TL(FMath::Clamp(CamPt.X - HalfW, RectPos.X, RectPos.X + RectSize.X), FMath::Clamp(CamPt.Y - HalfH, RectPos.Y, RectPos.Y + RectSize.Y));
    const FVector2D BR(FMath::Clamp(CamPt.X + HalfW, RectPos.X, RectPos.X + RectSize.X), FMath::Clamp(CamPt.Y + HalfH, RectPos.Y, RectPos.Y + RectSize.Y));
    const FVector2D TR(BR.X, TL.Y), BL(TL.X, BR.Y);
    const FLinearColor CamCol(0.95f, 0.95f, 0.98f, 0.9f);
    DrawMinimapLine(Canvas, TL, TR, CamCol, 1.5f);
    DrawMinimapLine(Canvas, TR, BR, CamCol, 1.5f);
    DrawMinimapLine(Canvas, BR, BL, CamCol, 1.5f);
    DrawMinimapLine(Canvas, BL, TL, CamCol, 1.5f);

    // Border outline
    const FLinearColor FrameCol(0.45f, 0.52f, 0.58f, 0.85f);
    const FVector2D FTL = RectPos, FTR(RectPos.X + RectSize.X, RectPos.Y), FBR = RectPos + RectSize, FBL(RectPos.X, RectPos.Y + RectSize.Y);
    DrawMinimapLine(Canvas, FTL, FTR, FrameCol, 1.5f);
    DrawMinimapLine(Canvas, FTR, FBR, FrameCol, 1.5f);
    DrawMinimapLine(Canvas, FBR, FBL, FrameCol, 1.5f);
    DrawMinimapLine(Canvas, FBL, FTL, FrameCol, 1.5f);
}
