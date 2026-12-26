#include "WW3MinimapRenderer.h"
#include "WW3TacticalHUDHelper.h"
#include "WW3TerritorySubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "CanvasItem.h"

void FWW3MinimapRenderer::ComputeRect(float ViewportW, float ViewportH)
{
    // Responsive sizing: clean 184px at 720p, 240px at 1080p+, NEVER clipped off-screen!
    const float Dim = FMath::Clamp(ViewportH * 0.255f, 176.f, 248.f);
    RectSize = FVector2D(Dim, Dim);
    RectPos  = FVector2D(14.f, ViewportH - Dim - 12.f);
}

bool FWW3MinimapRenderer::ScreenToWorld(const FVector2D& ScreenPt, FVector& OutWorld) const
{
    if (ScreenPt.X < RectPos.X || ScreenPt.X > RectPos.X + RectSize.X ||
        ScreenPt.Y < RectPos.Y || ScreenPt.Y > RectPos.Y + RectSize.Y)
    {
        return false;
    }
    // North-to-South (Up-to-Down): Top = North (+X), Bottom = South (-X), Left = West (-Y), Right = East (+Y)
    const float U = (ScreenPt.X - RectPos.X) / FMath::Max(1.f, RectSize.X);
    const float V = (ScreenPt.Y - RectPos.Y) / FMath::Max(1.f, RectSize.Y);
    OutWorld.X = (0.5f - V) * WorldExtentUU;
    OutWorld.Y = (U - 0.5f) * WorldExtentUU;
    OutWorld.Z = 0.f;
    return true;
}

FVector2D FWW3MinimapRenderer::WorldToMinimap(const FVector& WorldLoc) const
{
    // North-to-South (Up-to-Down): +X (North) maps to Top (V=0), -X (South) maps to Bottom (V=1)
    const float U = FMath::Clamp((WorldLoc.Y / WorldExtentUU) + 0.5f, 0.f, 1.f);
    const float V = FMath::Clamp(0.5f - (WorldLoc.X / WorldExtentUU), 0.f, 1.f);
    return FVector2D(RectPos.X + U * RectSize.X, RectPos.Y + V * RectSize.Y);
}

void FWW3MinimapRenderer::Draw(UCanvas* Canvas, int32 PlayerTeam, const FVector& CameraFocusWorld, float CameraArmLength,
                               const UWW3TerritorySubsystem* Territory, const UWW3FogOfWarSubsystem* FoW,
                               const TArray<FWW3MinimapBlip>& Blips, const TArray<FWW3MinimapPing>& Pings,
                               UTexture2D* TerrainMapTex, float CameraYawDeg) const
{
    if (!Canvas) return;

    // 1. CoH3 Tactical Radar Bezel Frame
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, RectPos.X - 5.f, RectPos.Y - 22.f, RectSize.X + 10.f, RectSize.Y + 27.f,
        FLinearColor(0.04f, 0.055f, 0.07f, 0.95f), FLinearColor(0.36f, 0.42f, 0.46f, 0.85f),
        FLinearColor(0.84f, 0.68f, 0.28f, 0.95f), true);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("RADAR"), RectPos.X + 2.f, RectPos.Y - 18.f, FLinearColor(0.88f, 0.82f, 0.64f, 0.95f), 0.70f);

    // 2. Real Orthographic Textured Landscape Backdrop rotated 90 deg CCW so North (+X) is UP and South (-X) is DOWN
    bool bHasRealTopoMap = false;
    if (IsTextureReadyForCanvas(TerrainMapTex))
    {
        if (const FTextureResource* TerrainRes = TerrainMapTex->GetResource())
        {
            bHasRealTopoMap = true;
            const FLinearColor MapTint(1.0f, 1.0f, 1.0f, 1.f);
            const FVector2D TL(RectPos.X, RectPos.Y);
            const FVector2D TR(RectPos.X + RectSize.X, RectPos.Y);
            const FVector2D BR(RectPos.X + RectSize.X, RectPos.Y + RectSize.Y);
            const FVector2D BL(RectPos.X, RectPos.Y + RectSize.Y);
            // Texture U = World.X (North=1, South=0), Texture V = World.Y (West=0, East=1)
            const FVector2D UV_TL(1.f, 0.f); // North-West
            const FVector2D UV_TR(1.f, 1.f); // North-East
            const FVector2D UV_BR(0.f, 1.f); // South-East
            const FVector2D UV_BL(0.f, 0.f); // South-West

            CachedTerrainTris.Reset(2);
            FCanvasUVTri& T1 = CachedTerrainTris.AddDefaulted_GetRef();
            T1.V0_Pos = TL; T1.V0_UV = UV_TL; T1.V0_Color = MapTint;
            T1.V1_Pos = TR; T1.V1_UV = UV_TR; T1.V1_Color = MapTint;
            T1.V2_Pos = BR; T1.V2_UV = UV_BR; T1.V2_Color = MapTint;

            FCanvasUVTri& T2 = CachedTerrainTris.AddDefaulted_GetRef();
            T2.V0_Pos = TL; T2.V0_UV = UV_TL; T2.V0_Color = MapTint;
            T2.V1_Pos = BR; T2.V1_UV = UV_BR; T2.V1_Color = MapTint;
            T2.V2_Pos = BL; T2.V2_UV = UV_BL; T2.V2_Color = MapTint;

            FCanvasTriangleItem MapItem(CachedTerrainTris, TerrainRes);
            MapItem.BlendMode = SE_BLEND_Opaque;
            Canvas->DrawItem(MapItem);
        }
        else
        {
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, RectPos.X, RectPos.Y, RectSize.X, RectSize.Y, FLinearColor(0.24f, 0.22f, 0.16f, 0.98f));
        }
    }
    else
    {
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, RectPos.X, RectPos.Y, RectSize.X, RectSize.Y, FLinearColor(0.24f, 0.22f, 0.16f, 0.98f));
    }

    // Subtle coordinate crosshairs ONLY on fallback solid-color backdrop (never clutter real topographic minimaps!)
    if (!bHasRealTopoMap)
    {
        const FLinearColor GridCol(0.75f, 0.78f, 0.70f, 0.12f);
        for (int32 i = 1; i < 4; ++i)
        {
            const float F = i / 4.f;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, RectPos.X + RectSize.X * F, RectPos.Y, RectPos.X + RectSize.X * F, RectPos.Y + RectSize.Y, GridCol, 1.f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, RectPos.X, RectPos.Y + RectSize.Y * F, RectPos.X + RectSize.X, RectPos.Y + RectSize.Y * F, GridCol, 1.f);
        }
    }

    // 3. Fog of War shading
    if (FoW && !FoW->bFogDisabled)
    {
        const TArray<uint8>& Grid = FoW->GetGridData();
        if (Grid.Num() == UWW3FogOfWarSubsystem::GridSize * UWW3FogOfWarSubsystem::GridSize)
        {
            constexpr int32 Step = 4;
            const float TileW = RectSize.X / (UWW3FogOfWarSubsystem::GridSize / Step);
            const float TileH = RectSize.Y / (UWW3FogOfWarSubsystem::GridSize / Step);
            for (int32 gy = 0; gy < UWW3FogOfWarSubsystem::GridSize; gy += Step)
            {
                for (int32 gx = 0; gx < UWW3FogOfWarSubsystem::GridSize; gx += Step)
                {
                    const uint8 St = Grid[gy * UWW3FogOfWarSubsystem::GridSize + gx];
                    if (St == static_cast<uint8>(EWW3FoWState::Visible)) continue;
                    const float Alpha = (St == static_cast<uint8>(EWW3FoWState::Explored)) ? 0.30f : 0.62f;
                    // North-to-South mapping: gx (+X North) goes bottom->top, gy (+Y East) goes left->right
                    const int32 ScreenCol = gy / Step;
                    const int32 ScreenRow = (UWW3FogOfWarSubsystem::GridSize - Step - gx) / Step;
                    FWW3TacticalHUDHelper::DrawRectFill(Canvas,
                        RectPos.X + ScreenCol * TileW,
                        RectPos.Y + ScreenRow * TileH,
                        TileW + 0.5f, TileH + 0.5f,
                        FLinearColor(0.02f, 0.03f, 0.04f, Alpha));
                }
            }
        }
    }

    // 4. Legacy geometric road network & colored square sector polygons:
    // ONLY draw when NO real topographic minimap texture is loaded — suppress completely over real T_Minimap_* textures
    // so live unit blips, town capture rings/flags, ping rings & camera frustum shine cleanly!
    if (Territory && !bHasRealTopoMap)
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

                FLinearColor RoadCol(0.56f, 0.54f, 0.48f, 0.72f);
                if (bCut)         RoadCol = FLinearColor(0.98f, 0.48f, 0.10f, 0.95f);
                else if (bPlySup) RoadCol = FLinearColor(0.24f, 0.90f, 0.42f, 0.90f);
                else if (bEneSup) RoadCol = FLinearColor(0.92f, 0.26f, 0.22f, 0.85f);

                FWW3TacticalHUDHelper::DrawLine2D(Canvas, PA.X, PA.Y, PB.X, PB.Y, RoadCol, bCut ? 1.8f : 2.3f);
            }
        }

        for (const FWW3CapturableRecord& Site : Territory->GetCapturables())
        {
            if (Site.bDestroyed) continue;
            const FVector2D P = WorldToMinimap(Site.Location);
            FLinearColor SC(0.96f, 0.84f, 0.30f, 1.f);
            if (Site.OwnerTeam == PlayerTeam) SC = FLinearColor(0.24f, 0.96f, 0.44f, 1.f);
            else if (Site.OwnerTeam >= 0)     SC = FLinearColor(0.96f, 0.28f, 0.22f, 1.f);
            // Sector influence halo
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - 8.f, P.Y - 8.f, 16.f, 16.f, FLinearColor(SC.R, SC.G, SC.B, 0.16f));
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - 4.5f, P.Y - 4.5f, 9.f, 9.f, FLinearColor(0.02f, 0.02f, 0.02f, 0.95f));
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - 3.2f, P.Y - 3.2f, 6.4f, 6.4f, SC);
        }

        for (const FWW3Crater& Cr : Territory->GetCraters())
        {
            const FVector2D P = WorldToMinimap(Cr.Location);
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - 2.5f, P.Y - 2.5f, 5.f, 5.f, FLinearColor(1.f, 0.55f, 0.1f, 0.95f));
        }
    }

    // 5. Unit & building blips
    for (const FWW3MinimapBlip& B : Blips)
    {
        const FVector2D P = WorldToMinimap(B.WorldLoc);
        const float S = B.bHero ? 6.5f : (B.bBuilding ? 5.5f : FMath::Max(2.8f, B.SizePx));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - S * 0.5f - 0.6f, P.Y - S * 0.5f - 0.6f, S + 1.2f, S + 1.2f, FLinearColor(0.f, 0.f, 0.f, 0.85f));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - S * 0.5f, P.Y - S * 0.5f, S, S, B.Color);
    }

    // 6. Animated Tactical Alert Pings on Radar
    for (const FWW3MinimapPing& Pg : Pings)
    {
        const FVector2D P = WorldToMinimap(Pg.WorldLoc);
        const float R = FMath::Lerp(4.f, 16.f, Pg.Phase01);
        const FLinearColor C(Pg.Color.R, Pg.Color.G, Pg.Color.B, (1.f - Pg.Phase01) * 0.95f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X - R, P.Y - R, P.X + R, P.Y - R, C, 1.6f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X + R, P.Y - R, P.X + R, P.Y + R, C, 1.6f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X + R, P.Y + R, P.X - R, P.Y + R, C, 1.6f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X - R, P.Y + R, P.X - R, P.Y - R, C, 1.6f);
    }

    // 7. Crisp White RTS Camera-Frustum Trapezoid (North-Up: Yaw=0 points STRAIGHT UP, Yaw=90 points RIGHT!)
    const FVector2D CamPt = WorldToMinimap(CameraFocusWorld);
    const float HalfH = FMath::Clamp((CameraArmLength * 0.44f / WorldExtentUU) * RectSize.Y, 9.f, RectSize.Y * 0.32f);
    const float FarHalfW  = HalfH * 1.68f;
    const float NearHalfW = HalfH * 1.12f;
    const float YawRad = FMath::DegreesToRadians(CameraYawDeg);
    const FVector2D Fwd(FMath::Sin(YawRad), -FMath::Cos(YawRad));
    const FVector2D Rgt(FMath::Cos(YawRad),  FMath::Sin(YawRad));

    auto ClampMinimap = [&](const FVector2D& P) -> FVector2D
    {
        return FVector2D(
            FMath::Clamp(P.X, RectPos.X + 1.f, RectPos.X + RectSize.X - 1.f),
            FMath::Clamp(P.Y, RectPos.Y + 1.f, RectPos.Y + RectSize.Y - 1.f));
    };

    const FVector2D FarL  = ClampMinimap(CamPt + Fwd * HalfH - Rgt * FarHalfW);
    const FVector2D FarR  = ClampMinimap(CamPt + Fwd * HalfH + Rgt * FarHalfW);
    const FVector2D NearR = ClampMinimap(CamPt - Fwd * HalfH + Rgt * NearHalfW);
    const FVector2D NearL = ClampMinimap(CamPt - Fwd * HalfH - Rgt * NearHalfW);

    const FLinearColor CamCol(1.0f, 1.0f, 1.0f, 0.96f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, FarL.X,  FarL.Y,  FarR.X,  FarR.Y,  CamCol, 1.8f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, FarR.X,  FarR.Y,  NearR.X, NearR.Y, CamCol, 1.6f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, NearR.X, NearR.Y, NearL.X, NearL.Y, CamCol, 1.6f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, NearL.X, NearL.Y, FarL.X,  FarL.Y,  CamCol, 1.6f);

    // Inner radar outline + crisp N / S / W / E compass indicators
    const FLinearColor InnerCol(0.45f, 0.50f, 0.52f, 0.72f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, RectPos.X, RectPos.Y, RectPos.X + RectSize.X, RectPos.Y, InnerCol, 1.f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, RectPos.X + RectSize.X, RectPos.Y, RectPos.X + RectSize.X, RectPos.Y + RectSize.Y, InnerCol, 1.f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, RectPos.X + RectSize.X, RectPos.Y + RectSize.Y, RectPos.X, RectPos.Y + RectSize.Y, InnerCol, 1.f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, RectPos.X, RectPos.Y + RectSize.Y, RectPos.X, RectPos.Y, InnerCol, 1.f);

    const float MidX = RectPos.X + RectSize.X * 0.5f;
    const float MidY = RectPos.Y + RectSize.Y * 0.5f;
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, MidX - 9.f, RectPos.Y + 2.f, 18.f, 13.f, FLinearColor(0.03f, 0.04f, 0.05f, 0.78f));
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("N"), MidX, RectPos.Y + 1.f, FLinearColor(1.0f, 0.86f, 0.32f, 0.98f), 0.72f, false, true);
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, MidX - 8.f, RectPos.Y + RectSize.Y - 15.f, 16.f, 13.f, FLinearColor(0.03f, 0.04f, 0.05f, 0.72f));
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("S"), MidX, RectPos.Y + RectSize.Y - 16.f, FLinearColor(0.82f, 0.80f, 0.72f, 0.90f), 0.68f, false, true);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("W"), RectPos.X + 8.f, MidY - 6.f, FLinearColor(0.76f, 0.76f, 0.70f, 0.78f), 0.62f, false, true);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("E"), RectPos.X + RectSize.X - 8.f, MidY - 6.f, FLinearColor(0.76f, 0.76f, 0.70f, 0.78f), 0.62f, false, true);
}
