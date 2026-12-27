#include "WW3CohHud.h"
#include "WW3GameMode.h"
#include "WW3MapAuthoring.h"
#include "WW3TownEconomySubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "WW3TacticalHUDHelper.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "CanvasItem.h"
#include "TextureResource.h"
#include "Algo/Reverse.h"
#include "Misc/PackageName.h"
#include "UObject/SoftObjectPath.h"

namespace
{
    constexpr float CohBezelInnerHoleFrac = 0.372f; // matches T_Coh_MinimapBezel.png inner hole (0.74 * 0.5)

    // Calibrated sRGB -> Linear cast gunmetal steel & weathered military brass palette (ZERO cyan wireframe!)
    FORCEINLINE FLinearColor CohSRGB(uint8 R, uint8 G, uint8 B, float Alpha = 1.f)
    {
        FLinearColor C = FLinearColor::FromSRGBColor(FColor(R, G, B, 255));
        C.A = Alpha;
        return C;
    }

    const FLinearColor& CohOuterGrooveCol()    { static const FLinearColor C = CohSRGB(0x09, 0x0B, 0x0D, 0.99f); return C; }
    const FLinearColor& CohDeepShadowCol()     { static const FLinearColor C = CohSRGB(0x14, 0x17, 0x1A, 0.98f); return C; }
    const FLinearColor& CohMachinedBevelHi()   { static const FLinearColor C = CohSRGB(0x6A, 0x71, 0x78, 0.94f); return C; }
    const FLinearColor& CohInnerDividerCol()   { static const FLinearColor C = CohSRGB(0x3E, 0x44, 0x4B, 0.90f); return C; }
    const FLinearColor& CohWeatheredBrassCol() { static const FLinearColor C = CohSRGB(0xA6, 0x8B, 0x52, 0.96f); return C; }
    const FLinearColor& CohBtnSlateEnabled()   { static const FLinearColor C = CohSRGB(0x24, 0x29, 0x2E, 0.96f); return C; }
    const FLinearColor& CohBtnSlateLocked()    { static const FLinearColor C = CohSRGB(0x12, 0x15, 0x18, 0.96f); return C; }

    UTexture2D* LoadCohTexCached(TMap<FName, TObjectPtr<UTexture2D>>& Cache, TSet<FName>& MissingKeys, const FName Key, const TCHAR* PkgPath)
    {
        if (const TObjectPtr<UTexture2D>* Found = Cache.Find(Key))
        {
            UTexture2D* T = Found->Get();
            if (IsValid(T))
            {
                return IsTextureReadyForCanvas(T) ? T : nullptr;
            }
            Cache.Remove(Key);
        }
        if (MissingKeys.Contains(Key))
        {
            return nullptr;
        }
        if (FPackageName::IsValidLongPackageName(PkgPath) && FPackageName::DoesPackageExist(PkgPath))
        {
            const FString ObjPath = FString::Printf(TEXT("%s.%s"), PkgPath, *FPackageName::GetShortName(PkgPath));
            FSoftObjectPath SoftPath(ObjPath);
            if (UTexture2D* Loaded = Cast<UTexture2D>(SoftPath.TryLoad()))
            {
                Cache.Add(Key, Loaded);
                return IsTextureReadyForCanvas(Loaded) ? Loaded : nullptr;
            }
        }
        MissingKeys.Add(Key);
        return nullptr;
    }

    /** Returns true if point P is inside circle (C, R). */
    FORCEINLINE bool PointInCircle(const FVector2D& P, const FVector2D& C, float R)
    {
        return FVector2D::DistSquared(P, C) <= R * R;
    }

    /** Clips a convex or simple polygon against a single inward half-plane dot(P - Orig, N) >= 0. */
    void ClipPolyHalfPlane(const TArray<FVector2D>& InPoly, TArray<FVector2D>& OutPoly, const FVector2D& PlaneOrig, const FVector2D& InwardN)
    {
        OutPoly.Reset();
        const int32 N = InPoly.Num();
        if (N == 0) return;

        auto Dist = [&](const FVector2D& Pt) -> float
        {
            return FVector2D::DotProduct(Pt - PlaneOrig, InwardN);
        };

        FVector2D Prev = InPoly[N - 1];
        float DPrev = Dist(Prev);
        for (int32 i = 0; i < N; ++i)
        {
            const FVector2D Cur = InPoly[i];
            const float DCur = Dist(Cur);
            const bool bPrevIn = (DPrev >= 0.f);
            const bool bCurIn = (DCur >= 0.f);

            if (bCurIn)
            {
                if (!bPrevIn)
                {
                    const float Denom = DPrev - DCur;
                    const float T = (FMath::Abs(Denom) > 1e-5f) ? FMath::Clamp(DPrev / Denom, 0.f, 1.f) : 0.f;
                    OutPoly.Add(FMath::Lerp(Prev, Cur, T));
                }
                OutPoly.Add(Cur);
            }
            else if (bPrevIn)
            {
                const float Denom = DPrev - DCur;
                const float T = (FMath::Abs(Denom) > 1e-5f) ? FMath::Clamp(DPrev / Denom, 0.f, 1.f) : 0.f;
                OutPoly.Add(FMath::Lerp(Prev, Cur, T));
            }
            Prev = Cur;
            DPrev = DCur;
        }
    }

    /** Clips a 2D polygon to a regular N-gon approximating circle (Center, Radius). */
    void ClipPolyToCircle(TArray<FVector2D>& Poly, const FVector2D& Center, float Radius, int32 Sides = 24)
    {
        if (Poly.Num() < 3) return;
        TArray<FVector2D> Scratch;
        Scratch.Reserve(Poly.Num() + Sides);
        const float Apothem = Radius * FMath::Cos(PI / static_cast<float>(Sides));
        for (int32 s = 0; s < Sides; ++s)
        {
            const float Ang = (2.f * PI * static_cast<float>(s)) / static_cast<float>(Sides);
            const FVector2D OutN(FMath::Cos(Ang), FMath::Sin(Ang));
            const FVector2D InN = -OutN;
            const FVector2D PlanePt = Center + OutN * Apothem;
            ClipPolyHalfPlane(Poly, Scratch, PlanePt, InN);
            Swap(Poly, Scratch);
            if (Poly.Num() < 3) return;
        }
    }

    /** Draws a thick 2D dashed segment between A and B. */
    void DrawDashedLine(UCanvas* Canvas, const FVector2D& A, const FVector2D& B,
                        const FLinearColor& Color, float Thickness, float DashLen, float GapLen)
    {
        const float TotalLen = FVector2D::Distance(A, B);
        if (TotalLen < 1.f) return;
        const FVector2D Dir = (B - A) / TotalLen;
        float Pos = 0.f;
        while (Pos < TotalLen)
        {
            const float End = FMath::Min(TotalLen, Pos + DashLen);
            const FVector2D P0 = A + Dir * Pos;
            const FVector2D P1 = A + Dir * End;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P0.X, P0.Y, P1.X, P1.Y, Color, Thickness);
            Pos += DashLen + GapLen;
        }
    }

    /** Draws a textured or flat-colored quad slice (for 9-slice panel borders). */
    void DrawUVSlice(UCanvas* Canvas, const FTextureResource* Res,
                     float X, float Y, float W, float H,
                     float U0, float V0, float U1, float V1,
                     const FLinearColor& Tint)
    {
        if (!Canvas || !Res || W <= 0.25f || H <= 0.25f) return;
        FCanvasTileItem Item(FVector2D(X, Y), Res, FVector2D(W, H), FVector2D(U0, V0), FVector2D(U1, V1), Tint);
        Item.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Item);
    }

    /** Clips a line segment to circle (C, R) using quadratic solve; returns true if any visible portion remains. */
    bool ClipSegmentToCircle(const FVector2D& A, const FVector2D& B, const FVector2D& C, float R, FVector2D& OutA, FVector2D& OutB)
    {
        const FVector2D D = B - A;
        const FVector2D F = A - C;
        const float AA = FVector2D::DotProduct(D, D);
        if (AA < 1e-4f)
        {
            if (FVector2D::DotProduct(F, F) <= R * R) { OutA = A; OutB = B; return true; }
            return false;
        }
        const float BB = 2.f * FVector2D::DotProduct(F, D);
        const float CC = FVector2D::DotProduct(F, F) - R * R;
        float Disc = BB * BB - 4.f * AA * CC;
        if (Disc < 0.f) return false;
        Disc = FMath::Sqrt(Disc);
        const float T0 = FMath::Clamp((-BB - Disc) / (2.f * AA), 0.f, 1.f);
        const float T1 = FMath::Clamp((-BB + Disc) / (2.f * AA), 0.f, 1.f);
        if (T1 <= T0 + 1e-4f) return false;
        OutA = A + D * T0;
        OutB = A + D * T1;
        return true;
    }

    /** Returns signed 2D polygon area (positive = CCW in standard coords). */
    float SignedPolyArea(const TArray<FVector2D>& Poly)
    {
        float A = 0.f;
        const int32 N = Poly.Num();
        for (int32 i = 0; i < N; ++i)
        {
            const FVector2D& P0 = Poly[i];
            const FVector2D& P1 = Poly[(i + 1) % N];
            A += (P0.X * P1.Y - P1.X * P0.Y);
        }
        return A * 0.5f;
    }

    /** Shared crisp font + scale resolver so MeasureCrispSmallText and DrawCrispSmallText stay 100% in sync. */
    FORCEINLINE void ResolveCrispFontAndScale(float InScale, UFont*& OutFont, float& OutEffScale)
    {
        // Prefer UE's smooth anti-aliased MediumFont (Roboto) instead of jagged legacy SmallFont bitmap
        OutFont = GEngine ? GEngine->GetMediumFont() : nullptr;
        if (OutFont)
        {
            OutEffScale = FMath::Clamp(InScale * 0.84f, 0.56f, 1.56f);
        }
        else
        {
            OutFont = GEngine ? GEngine->GetSmallFont() : nullptr;
            OutEffScale = FMath::Clamp(InScale, 0.90f, 1.85f);
        }
    }
}

FWW3CohHudLayout FWW3CohHudLayout::Compute(float ClipX, float ClipY)
{
    FWW3CohHudLayout L;
    L.ViewportW = FMath::Max(640.f, ClipX);
    L.ViewportH = FMath::Max(480.f, ClipY);
    L.Scale = FMath::Clamp(FMath::Min(L.ViewportW / 1600.f, L.ViewportH / 900.f), 0.72f, 2.40f);

    const float S = L.Scale;
    const float Pad = FMath::RoundToFloat(4.f * S);
    const float Gap = FMath::RoundToFloat(4.f * S);

    // Bottom bar ~21.2% of viewport height (target 20-22%)
    const float BarH = FMath::RoundToFloat(L.ViewportH * 0.212f);
    const float BarY = L.ViewportH - BarH;
    L.BottomBarRect = FVector4(0.f, BarY, L.ViewportW, BarH);

    // (a) Circular minimap steel ring bezel, rising slightly above bar top like CoH MW3
    const float BezelDiam = FMath::RoundToFloat(BarH * 1.14f);
    const float BezelX = Pad;
    const float BezelY = L.ViewportH - BezelDiam - FMath::RoundToFloat(2.f * S);
    L.MinimapBezelRect = FVector4(BezelX, BezelY, BezelDiam, BezelDiam);
    L.MinimapCenter = FVector2D(BezelX + BezelDiam * 0.5f, BezelY + BezelDiam * 0.5f);
    L.MinimapInnerRadius = BezelDiam * CohBezelInnerHoleFrac;
    L.MinimapTiltDeg = 18.f;

    // (b) Resource stack (Manpower / Munitions / Fuel + Pop Cap)
    const float ResX = BezelX + BezelDiam + Gap;
    const float ResW = FMath::RoundToFloat(FMath::Clamp(140.f * S, 106.f, L.ViewportW * 0.088f));
    const float ResY = BarY + Pad;
    const float ResH = BarH - Pad * 2.f;
    L.ResourceStackRect = FVector4(ResX, ResY, ResW, ResH);

    // (e) Command Grid (4 cols x 3 rows + slim tab row), bottom-right
    L.CommandTabH = FMath::RoundToFloat(24.f * S);
    L.CommandGridPad = FMath::RoundToFloat(6.f * S);
    L.CommandCellGap = FMath::Max(2.f, FMath::RoundToFloat(3.f * S));
    const float AvailGridH = BarH - Pad * 2.f - L.CommandTabH - FMath::RoundToFloat(4.f * S) - L.CommandGridPad * 2.f;
    L.CommandCellH = FMath::Max(24.f, (AvailGridH - L.CommandCellGap * 2.f) / 3.f);
    L.CommandCellW = FMath::RoundToFloat(L.CommandCellH * 1.24f);
    const float CmdW = FMath::RoundToFloat(L.CommandCellW * 4.f + L.CommandCellGap * 3.f + L.CommandGridPad * 2.f);
    const float CmdX = L.ViewportW - CmdW - Pad;
    const float CmdY = BarY + Pad;
    const float CmdH = BarH - Pad * 2.f;
    L.CommandGridRect = FVector4(CmdX, CmdY, CmdW, CmdH);

    // (c) Commander Call-In Strip + (d) Selection Card in center span
    const float CtrX = ResX + ResW + Gap;
    const float CtrW = FMath::Max(260.f, CmdX - Gap - CtrX);
    const float CallH = FMath::RoundToFloat(FMath::Max(36.f, BarH * 0.285f));
    const float CallY = BarY + Pad;
    L.CallInStripRect = FVector4(CtrX, CallY, CtrW, CallH);

    const float SelY = CallY + CallH + Gap;
    const float SelH = (L.ViewportH - Pad) - SelY;
    L.SelectionCardRect = FVector4(CtrX, SelY, CtrW, SelH);

    // Top of screen: slim centered score/victory bar + top-left event notification stack
    const float ScoreW = FMath::RoundToFloat(FMath::Min(L.ViewportW * 0.36f, 400.f * S));
    const float ScoreH = FMath::RoundToFloat(42.f * S);
    const float ScoreX = FMath::RoundToFloat((L.ViewportW - ScoreW) * 0.5f);
    const float ScoreY = FMath::RoundToFloat(8.f * S);
    L.TopScoreBarRect = FVector4(ScoreX, ScoreY, ScoreW, ScoreH);

    const float EvX = FMath::RoundToFloat(10.f * S);
    const float EvY = FMath::RoundToFloat(10.f * S);
    const float EvW = FMath::RoundToFloat(FMath::Min(ScoreX - EvX - Gap * 2.f, 270.f * S));
    const float EvH = FMath::RoundToFloat(132.f * S);
    L.EventNotifyRect = FVector4(EvX, EvY, FMath::Max(120.f, EvW), EvH);

    return L;
}

bool FWW3CohHudLayout::RectsOverlap(const FVector4& A, const FVector4& B)
{
    return (A.X < B.X + B.Z - 0.5f) && (A.X + A.Z > B.X + 0.5f) &&
           (A.Y < B.Y + B.W - 0.5f) && (A.Y + A.W > B.Y + 0.5f);
}

bool FWW3CohHudLayout::VerifyZeroOverlap(float ClipX, float ClipY, FString& OutDiag)
{
    const FWW3CohHudLayout L = Compute(ClipX, ClipY);
    const TPair<const TCHAR*, FVector4> Rects[] = {
        { TEXT("TopScoreBar"), L.TopScoreBarRect },
        { TEXT("EventNotify"), L.EventNotifyRect },
        { TEXT("MinimapBezel"), L.MinimapBezelRect },
        { TEXT("ResourceStack"), L.ResourceStackRect },
        { TEXT("CallInStrip"), L.CallInStripRect },
        { TEXT("SelectionCard"), L.SelectionCardRect },
        { TEXT("CommandGrid"), L.CommandGridRect }
    };
    const int32 Count = UE_ARRAY_COUNT(Rects);
    for (int32 i = 0; i < Count; ++i)
    {
        const FVector4& R = Rects[i].Value;
        if (R.X < -0.5f || R.Y < -0.5f || R.X + R.Z > ClipX + 0.5f || R.Y + R.W > ClipY + 0.5f)
        {
            OutDiag = FString::Printf(TEXT("%dx%d: %s out of bounds (%.1f,%.1f %.1fx%.1f)"),
                FMath::RoundToInt(ClipX), FMath::RoundToInt(ClipY), Rects[i].Key, R.X, R.Y, R.Z, R.W);
            return false;
        }
        for (int32 j = i + 1; j < Count; ++j)
        {
            if (RectsOverlap(R, Rects[j].Value))
            {
                OutDiag = FString::Printf(TEXT("%dx%d: %s overlaps %s"),
                    FMath::RoundToInt(ClipX), FMath::RoundToInt(ClipY), Rects[i].Key, Rects[j].Key);
                return false;
            }
        }
    }
    OutDiag = FString::Printf(TEXT("%dx%d CoH HUD OK (Scale=%.2f)"), FMath::RoundToInt(ClipX), FMath::RoundToInt(ClipY), L.Scale);
    return true;
}

FWW3CohHudTexSet FWW3CohHudDraw::ResolveTextures(TMap<FName, TObjectPtr<UTexture2D>>& Cache, TSet<FName>& MissingKeys)
{
    FWW3CohHudTexSet T;
    T.BrushedGunmetal  = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_BrushedGunmetal"),  TEXT("/Game/UI/CohHud/T_Coh_BrushedGunmetal"));
    T.BevelFrame       = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_BevelFrame"),       TEXT("/Game/UI/CohHud/T_Coh_BevelFrame"));
    T.Rivet            = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_Rivet"),            TEXT("/Game/UI/CohHud/T_Coh_Rivet"));
    T.MinimapBezel     = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_MinimapBezel"),     TEXT("/Game/UI/CohHud/T_Coh_MinimapBezel"));
    T.BtnNormal        = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_BtnNormal"),        TEXT("/Game/UI/CohHud/T_Coh_BtnNormal"));
    T.BtnHover         = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_BtnHover"),         TEXT("/Game/UI/CohHud/T_Coh_BtnHover"));
    T.BtnPressed       = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_BtnPressed"),       TEXT("/Game/UI/CohHud/T_Coh_BtnPressed"));
    T.TooltipBg        = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_TooltipBg"),        TEXT("/Game/UI/CohHud/T_Coh_TooltipBg"));
    T.IconManpower     = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_Icon_Manpower"),    TEXT("/Game/UI/CohHud/T_Coh_Icon_Manpower"));
    T.IconMunitions    = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_Icon_Munitions"),   TEXT("/Game/UI/CohHud/T_Coh_Icon_Munitions"));
    T.IconFuel         = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_Icon_Fuel"),        TEXT("/Game/UI/CohHud/T_Coh_Icon_Fuel"));
    T.IconPop          = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_Icon_Pop"),         TEXT("/Game/UI/CohHud/T_Coh_Icon_Pop"));
    T.IconTabBuild     = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_Icon_TabBuild"),    TEXT("/Game/UI/CohHud/T_Coh_Icon_TabBuild"));
    T.IconTabAbilities = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_Icon_TabAbilities"),TEXT("/Game/UI/CohHud/T_Coh_Icon_TabAbilities"));
    T.IconTabStances   = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_Icon_TabStances"),  TEXT("/Game/UI/CohHud/T_Coh_Icon_TabStances"));
    T.AlertIcon        = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_AlertIcon"),        TEXT("/Game/UI/CohHud/T_Coh_AlertIcon"));
    T.StarVP           = LoadCohTexCached(Cache, MissingKeys, TEXT("T_Coh_StarVP"),           TEXT("/Game/UI/CohHud/T_Coh_StarVP"));
    return T;
}

UTexture2D* FWW3CohHudDraw::ResolveUnitPortrait(TMap<FName, TObjectPtr<UTexture2D>>& Cache, TSet<FName>& MissingKeys,
                                                FName FactionKey, FName UnitKey, const FString& UnitName,
                                                EWW3Category Category, bool bIsBuilding)
{
    const FString Fac = FactionKey.ToString().ToUpper().TrimStartAndEnd();
    const bool bWestern =
        Fac == TEXT("US") || Fac == TEXT("USA") || Fac == TEXT("COALITION") ||
        Fac == TEXT("GB") || Fac == TEXT("UK")  || Fac == TEXT("DE") || Fac == TEXT("FR") ||
        Fac == TEXT("IL") || Fac == TEXT("JP")  || Fac == TEXT("KR") || Fac == TEXT("UA") ||
        Fac == TEXT("AE") || Fac == TEXT("SA")  || Fac == TEXT("TR") || Fac == TEXT("IN");

    const FString KeyL = UnitKey.ToString().ToLower();
    const FString NameL = UnitName.ToLower();
    const FString Combined = KeyL + TEXT(" ") + NameL;

    const TCHAR* PortraitStem = nullptr;

    if (bIsBuilding || Category == EWW3Category::Building)
    {
        if (KeyL == TEXT("hq") || KeyL == TEXT("barracks") || KeyL == TEXT("factory") || KeyL == TEXT("airfield") ||
            KeyL == TEXT("depot") || KeyL == TEXT("uplink") ||
            Combined.Contains(TEXT("hq")) || Combined.Contains(TEXT("fob")) || Combined.Contains(TEXT("hangar")) ||
            Combined.Contains(TEXT("barracks")) || Combined.Contains(TEXT("factory")) || Combined.Contains(TEXT("base")))
        {
            PortraitStem = bWestern ? TEXT("T_UnitPort_Bld_FOB") : TEXT("T_UnitPort_Bld_Compound");
        }
        else
        {
            PortraitStem = TEXT("T_UnitPort_Bld_Compound");
        }
    }
    else if (Category == EWW3Category::Infantry)
    {
        PortraitStem = bWestern ? TEXT("T_UnitPort_Inf_US") : TEXT("T_UnitPort_Inf_OPFOR");
    }
    else if (Category == EWW3Category::Vehicle)
    {
        if (Combined.Contains(TEXT("abrams")) || Combined.Contains(TEXT("m1a2")) || Combined.Contains(TEXT("m1a1")))
            PortraitStem = TEXT("T_UnitPort_M1A2_Abrams");
        else if (Combined.Contains(TEXT("bradley")) || Combined.Contains(TEXT("m2a3")) || Combined.Contains(TEXT("m2a2")))
            PortraitStem = TEXT("T_UnitPort_M2A3_Bradley");
        else if (Combined.Contains(TEXT("lav")) || Combined.Contains(TEXT("stryker")))
            PortraitStem = TEXT("T_UnitPort_LAV25");
        else if (Combined.Contains(TEXT("humvee")) || Combined.Contains(TEXT("hmmwv")) || Combined.Contains(TEXT("m1151")))
            PortraitStem = TEXT("T_UnitPort_M1151_Humvee");
        else if (Combined.Contains(TEXT("t-72")) || Combined.Contains(TEXT("t72")) || Combined.Contains(TEXT("t-80")) || Combined.Contains(TEXT("t-90")) || Combined.Contains(TEXT("karrar")))
            PortraitStem = TEXT("T_UnitPort_T72A");
        else if (Combined.Contains(TEXT("t-55")) || Combined.Contains(TEXT("t55")) || Combined.Contains(TEXT("t-62")) || Combined.Contains(TEXT("t-54")) || Combined.Contains(TEXT("zulfiqar")))
            PortraitStem = TEXT("T_UnitPort_T55A");
        else if (Combined.Contains(TEXT("bmp")))
            PortraitStem = TEXT("T_UnitPort_BMP1");
        else if (Combined.Contains(TEXT("btr")))
            PortraitStem = TEXT("T_UnitPort_BTR80");
        else if (Combined.Contains(TEXT("zu-23")) || Combined.Contains(TEXT("zu23")) || Combined.Contains(TEXT("shilka")) || KeyL == TEXT("aa"))
            PortraitStem = bWestern ? TEXT("T_UnitPort_LAV25") : TEXT("T_UnitPort_Hilux_ZU23");
        else if (Combined.Contains(TEXT("hilux")) || Combined.Contains(TEXT("dshk")) || Combined.Contains(TEXT("technical")))
            PortraitStem = TEXT("T_UnitPort_Hilux_DShK");
        else if (KeyL == TEXT("tank") || KeyL == TEXT("super_tank") || Combined.Contains(TEXT("tank")) || Combined.Contains(TEXT("mbt")) || Combined.Contains(TEXT("leopard")) || Combined.Contains(TEXT("merkava")))
            PortraitStem = bWestern ? TEXT("T_UnitPort_M1A2_Abrams") : TEXT("T_UnitPort_T72A");
        else if (KeyL == TEXT("raidlead"))
            PortraitStem = bWestern ? TEXT("T_UnitPort_M2A3_Bradley") : TEXT("T_UnitPort_T55A");
        else if (KeyL == TEXT("ifv") || KeyL == TEXT("arty") || KeyL == TEXT("mlrs") || KeyL == TEXT("spg") || Combined.Contains(TEXT("artillery")) || Combined.Contains(TEXT("mlrs")) || Combined.Contains(TEXT("himars")) || Combined.Contains(TEXT("grad")))
            PortraitStem = bWestern ? TEXT("T_UnitPort_M2A3_Bradley") : TEXT("T_UnitPort_BMP1");
        else if (KeyL == TEXT("apc") || KeyL == TEXT("recon") || KeyL == TEXT("ew") || Combined.Contains(TEXT("apc")) || Combined.Contains(TEXT("scout")))
            PortraitStem = bWestern ? TEXT("T_UnitPort_LAV25") : TEXT("T_UnitPort_BTR80");
        else if (KeyL == TEXT("jeep") || KeyL == TEXT("dozer") || KeyL == TEXT("harv") || KeyL == TEXT("ammot") || KeyL == TEXT("truck") || Combined.Contains(TEXT("truck")) || Combined.Contains(TEXT("supply")) || Combined.Contains(TEXT("recon patrol")))
            PortraitStem = bWestern ? TEXT("T_UnitPort_M1151_Humvee") : TEXT("T_UnitPort_Hilux_DShK");
        else
            PortraitStem = bWestern ? TEXT("T_UnitPort_M1A2_Abrams") : TEXT("T_UnitPort_T72A");
    }
    else
    {
        return nullptr;
    }

    const FString PkgPath = FString::Printf(TEXT("/Game/UI/CohHud/Portraits/%s"), PortraitStem);
    return LoadCohTexCached(Cache, MissingKeys, FName(PortraitStem), *PkgPath);
}

void FWW3CohHudDraw::DrawCoverShieldIcon(UCanvas* Canvas, float CenterX, float TopY, float Size,
                                         EWW3CombatCoverState CoverState, bool bUnderFire)
{
    if (!Canvas || Size <= 4.f) return;
    if (CoverState == EWW3CombatCoverState::Exposed && !bUnderFire)
    {
        return;
    }

    FLinearColor FillCol;
    FLinearColor SpecCol;
    FLinearColor RimCol(0.04f, 0.05f, 0.06f, 0.94f);
    switch (CoverState)
    {
    case EWW3CombatCoverState::Heavy:
        FillCol = FLinearColor(0.18f, 0.84f, 0.34f, 0.96f); // CoH emerald green
        SpecCol = FLinearColor(0.72f, 1.00f, 0.78f, 0.42f);
        break;
    case EWW3CombatCoverState::Dugout:
        FillCol = FLinearColor(0.20f, 0.88f, 0.48f, 0.98f); // CoH fortified green
        SpecCol = FLinearColor(0.78f, 1.00f, 0.88f, 0.45f);
        break;
    case EWW3CombatCoverState::Garrison:
        FillCol = FLinearColor(0.22f, 0.86f, 0.74f, 0.98f); // CoH garrison green-teal
        SpecCol = FLinearColor(0.80f, 1.00f, 0.96f, 0.48f);
        break;
    case EWW3CombatCoverState::Light:
        FillCol = FLinearColor(0.95f, 0.78f, 0.16f, 0.96f); // CoH amber yellow
        SpecCol = FLinearColor(1.00f, 0.94f, 0.66f, 0.42f);
        break;
    case EWW3CombatCoverState::Exposed:
    default:
        FillCol = FLinearColor(0.88f, 0.22f, 0.18f, 0.60f); // CoH faint red under fire
        SpecCol = FLinearColor(1.00f, 0.68f, 0.64f, 0.24f);
        RimCol  = FLinearColor(0.08f, 0.03f, 0.03f, 0.72f);
        break;
    }

    const float W = Size * 0.86f;
    const float H = Size;
    const float X0 = CenterX - W * 0.5f;
    const float Y0 = TopY;
    const float BodyH = H * 0.60f;
    const float CX = CenterX;

    // Dark backing border
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 - 1.f, Y0 - 1.f, W + 2.f, BodyH + 1.5f, RimCol);
    // Upper shield body
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0, Y0, W, BodyH, FillCol);
    // Subtle top metallic facet highlight
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 + 0.5f, Y0 + 0.5f, FMath::Max(1.f, W - 1.f), FMath::Max(1.5f, BodyH * 0.34f), SpecCol);

    // Lower pointed heater shield tip
    if (IsTextureReadyForCanvas(Canvas->DefaultTexture))
    {
        FCanvasUVTri Tri;
        Tri.V0_Pos = FVector2D(X0, Y0 + BodyH);
        Tri.V1_Pos = FVector2D(X0 + W, Y0 + BodyH);
        Tri.V2_Pos = FVector2D(CX, Y0 + H);
        Tri.V0_UV = Tri.V1_UV = Tri.V2_UV = FVector2D::ZeroVector;
        Tri.V0_Color = Tri.V1_Color = Tri.V2_Color = FillCol;
        FCanvasTriangleItem TipItem(Tri, Canvas->DefaultTexture->GetResource());
        TipItem.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(TipItem);
    }
    else
    {
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 + W * 0.2f, Y0 + BodyH, W * 0.6f, H - BodyH, FillCol);
    }

    // Crisp 1px shield perimeter outline
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0, Y0, X0 + W, Y0, RimCol, 1.1f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0, Y0, X0, Y0 + BodyH, RimCol, 1.1f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0 + W, Y0, X0 + W, Y0 + BodyH, RimCol, 1.1f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0, Y0 + BodyH, CX, Y0 + H, RimCol, 1.2f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0 + W, Y0 + BodyH, CX, Y0 + H, RimCol, 1.2f);
}

void FWW3CohHudDraw::DrawGroundCoverDot(UCanvas* Canvas, float ScreenX, float ScreenY, bool bHeavyCover, float Scale)
{
    if (!Canvas) return;
    const float S = FMath::Clamp(Scale, 0.72f, 2.2f);
    const float R = 4.2f * S;
    const float RimR = R + 1.5f * S;
    const float HiR = FMath::Max(1.35f, R * 0.36f);

    const FLinearColor DarkRim(0.015f, 0.020f, 0.022f, 0.94f);
    const FLinearColor FillCol = bHeavyCover
        ? CohSRGB(0x34, 0xE6, 0x5E, 0.96f)  // CoH heavy cover emerald green (#34E65E)
        : CohSRGB(0xFF, 0xD2, 0x36, 0.96f); // CoH light cover amber-yellow (#FFD236)
    const FLinearColor InnerHi = bHeavyCover
        ? CohSRGB(0xB4, 0xFF, 0xC6, 0.90f)
        : CohSRGB(0xFF, 0xF4, 0xB8, 0.90f);

    DrawFilledCircle(Canvas, ScreenX, ScreenY + 0.8f * S, RimR + 0.5f * S, FLinearColor(0.f, 0.f, 0.f, 0.42f), 14);
    DrawFilledCircle(Canvas, ScreenX, ScreenY, RimR, DarkRim, 14);
    DrawFilledCircle(Canvas, ScreenX, ScreenY, R, FillCol, 14);
    DrawFilledCircle(Canvas, ScreenX - R * 0.22f, ScreenY - R * 0.22f, HiR, InnerHi, 10);
}

void FWW3CohHudDraw::DrawTex(UCanvas* Canvas, UTexture2D* Tex, float X, float Y, float W, float H,
                             const FLinearColor& Tint, bool bTiled, float TilePx)
{
    if (!Canvas || !IsTextureReadyForCanvas(Tex) || W <= 0.f || H <= 0.f) return;
    if (const FTextureResource* Res = Tex->GetResource())
    {
        const float U1 = bTiled ? (W / FMath::Max(16.f, TilePx)) : 1.f;
        const float V1 = bTiled ? (H / FMath::Max(16.f, TilePx)) : 1.f;
        FCanvasTileItem Item(FVector2D(X, Y), Res, FVector2D(W, H), FVector2D(0.f, 0.f), FVector2D(U1, V1), Tint);
        Item.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Item);
    }
}

void FWW3CohHudDraw::DrawGunmetalPanel(UCanvas* Canvas, float X, float Y, float W, float H,
                                       const FWW3CohHudTexSet& Tex, bool bRivets,
                                       float TintMul, const FLinearColor& TopAccent)
{
    if (!Canvas || W <= 2.f || H <= 2.f) return;

    // Deep drop shadow underneath heavy cast-iron armor plate
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 3.f, Y + 4.f, W, H, FLinearColor(0.f, 0.f, 0.f, 0.78f));

    const float EdgePx = FMath::Clamp(FMath::Min(W, H) * 0.14f, 6.f, 15.f);
    const bool bHasBevelTex = IsTextureReadyForCanvas(Tex.BevelFrame);
    if (bHasBevelTex)
    {
        if (const FTextureResource* Res = Tex.BevelFrame->GetResource())
        {
            constexpr float U0 = 0.f, U1 = 0.088f, U2 = 0.912f, U3 = 1.f;
            // Warm neutral steel tint (eliminates any cool-blue cast)
            const FLinearColor Tint(0.95f * TintMul, 0.94f * TintMul, 0.91f * TintMul, 0.99f);
            const float MidW = FMath::Max(0.f, W - EdgePx * 2.f);
            const float MidH = FMath::Max(0.f, H - EdgePx * 2.f);

            // Top row
            DrawUVSlice(Canvas, Res, X, Y, EdgePx, EdgePx, U0, U0, U1, U1, Tint);
            DrawUVSlice(Canvas, Res, X + EdgePx, Y, MidW, EdgePx, U1, U0, U2, U1, Tint);
            DrawUVSlice(Canvas, Res, X + W - EdgePx, Y, EdgePx, EdgePx, U2, U0, U3, U1, Tint);
            // Middle row
            DrawUVSlice(Canvas, Res, X, Y + EdgePx, EdgePx, MidH, U0, U1, U1, U2, Tint);
            DrawUVSlice(Canvas, Res, X + EdgePx, Y + EdgePx, MidW, MidH, U1, U1, U2, U2, Tint);
            DrawUVSlice(Canvas, Res, X + W - EdgePx, Y + EdgePx, EdgePx, MidH, U2, U1, U3, U2, Tint);
            // Bottom row
            DrawUVSlice(Canvas, Res, X, Y + H - EdgePx, EdgePx, EdgePx, U0, U2, U1, U3, Tint);
            DrawUVSlice(Canvas, Res, X + EdgePx, Y + H - EdgePx, MidW, EdgePx, U1, U2, U2, U3, Tint);
            DrawUVSlice(Canvas, Res, X + W - EdgePx, Y + H - EdgePx, EdgePx, EdgePx, U2, U2, U3, U3, Tint);
        }
    }
    else
    {
        // Rich cast-gunmetal steel body fallback (#14171A base with subtle machined upper sheen)
        const FLinearColor BodyCol = CohSRGB(0x1B, 0x1E, 0x22, 0.98f) * FLinearColor(TintMul, TintMul, TintMul, 1.f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, W, H, BodyCol);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 3.f, Y + 3.f, FMath::Max(1.f, W - 6.f), FMath::Min(22.f, H * 0.22f),
            FLinearColor(0.55f, 0.54f, 0.52f, 0.055f));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 3.f, Y + H - FMath::Min(20.f, H * 0.25f), FMath::Max(1.f, W - 6.f), FMath::Min(20.f, H * 0.25f),
            FLinearColor(0.f, 0.f, 0.f, 0.26f));
    }

    // Draw brushed gunmetal steel grain strictly INSIDE the cast bevel frame (never covering the riveted outer bezel!)
    const float GrainInset = bHasBevelTex ? FMath::Max(6.f, EdgePx * 0.84f) : 6.f;
    if (IsTextureReadyForCanvas(Tex.BrushedGunmetal) && W > GrainInset * 2.f + 4.f && H > GrainInset * 2.f + 4.f)
    {
        DrawTex(Canvas, Tex.BrushedGunmetal, X + GrainInset, Y + GrainInset,
            W - GrainInset * 2.f, H - GrainInset * 2.f,
            FLinearColor(0.74f * TintMul, 0.73f * TintMul, 0.70f * TintMul, 0.68f), true, 180.f);
    }

    // Unified brushed metallic horizontal highlight sheen + lower forged weight gradient across every bottom-bar plate
    if (W > 14.f && H > 14.f)
    {
        const float SheenH = FMath::Clamp(H * 0.22f, 5.f, 24.f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 4.f, Y + 4.f, W - 8.f, SheenH,
            CohSRGB(0x64, 0x6B, 0x74, 0.085f));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 5.f, Y + 4.f + SheenH * 0.35f, W - 10.f, 1.2f,
            CohSRGB(0x9A, 0xA2, 0xAC, 0.09f));
        const float WeightH = FMath::Clamp(H * 0.24f, 6.f, 22.f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 4.f, Y + H - 4.f - WeightH, W - 8.f, WeightH,
            CohSRGB(0x0B, 0x0D, 0x10, 0.28f));
    }

    // Unified cast gunmetal steel 3-pass beveled framing (#646B74 machined highlight, #0B0D10 deep drop bevel, weathered bronze-steel outer rim)
    const FLinearColor OuterDropBevel   = CohSRGB(0x0B, 0x0D, 0x10, 0.99f);
    const FLinearColor MachinedHiBevel  = CohSRGB(0x64, 0x6B, 0x74, 0.96f);
    const FLinearColor BronzeSteelRim   = CohSRGB(0x74, 0x66, 0x4E, 0.68f);
    const FLinearColor& OuterGroove     = CohOuterGrooveCol();
    const FLinearColor& InnerDivider    = CohInnerDividerCol();

    // Pass 1: 2.8px deep #0B0D10 cast outer bevel + subtle weathered bronze-steel perimeter rim matching the circular minimap bezel
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y, X + W, Y, OuterDropBevel, 2.8f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y, X, Y + H, OuterDropBevel, 2.8f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y + H, X + W, Y + H, OuterDropBevel, 3.0f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + W, Y, X + W, Y + H, OuterDropBevel, 3.0f);
    if (W > 8.f && H > 8.f)
    {
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + 1.2f, Y + 1.2f, X + W - 1.2f, Y + 1.2f, BronzeSteelRim, 1.1f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + 1.2f, Y + H - 1.2f, X + W - 1.2f, Y + H - 1.2f, BronzeSteelRim, 1.0f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + 1.2f, Y + 1.2f, X + 1.2f, Y + H - 1.2f, BronzeSteelRim, 1.1f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + W - 1.2f, Y + 1.2f, X + W - 1.2f, Y + H - 1.2f, BronzeSteelRim, 1.0f);
    }

    // Pass 2: Crisp machined 2px bevels (#646B74 top/left highlight + #0B0D10 deep bottom/right drop bevel)
    if (W > 10.f && H > 10.f)
    {
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + 2.6f, Y + 2.6f, X + W - 2.6f, Y + 2.6f, MachinedHiBevel, 2.0f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + 2.6f, Y + 2.6f, X + 2.6f, Y + H - 2.6f, MachinedHiBevel, 2.0f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + 2.6f, Y + H - 2.6f, X + W - 2.6f, Y + H - 2.6f, OuterDropBevel, 2.4f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + W - 2.6f, Y + 2.6f, X + W - 2.6f, Y + H - 2.6f, OuterDropBevel, 2.4f);
    }

    // Pass 3: Recessed inner armor plate seam
    if (W > 20.f && H > 20.f)
    {
        const float Seam = 5.2f;
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + Seam, Y + Seam, X + W - Seam, Y + Seam, OuterGroove, 1.6f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + Seam, Y + Seam, X + Seam, Y + H - Seam, OuterGroove, 1.6f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + Seam, Y + H - Seam, X + W - Seam, Y + H - Seam, InnerDivider, 1.4f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + W - Seam, Y + Seam, X + W - Seam, Y + H - Seam, InnerDivider, 1.4f);
    }

    if (TopAccent.A > 0.01f)
    {
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 5.f, Y + 4.f, FMath::Max(1.f, W - 10.f), 2.0f, TopAccent);
    }

    // Machined cast-steel corner rivets strictly at the 4 outer corners (ZERO mid-edge rivets that could overlap text!)
    if (bRivets && W >= 48.f && H >= 32.f)
    {
        const float RivScale = FMath::Clamp(FMath::Min(W, H) / 140.f, 0.78f, 1.45f);
        const float RivR = FMath::Clamp(3.1f * RivScale, 2.5f, 4.4f);
        const float RivSz = RivR * 2.f;
        const float Off = 3.5f * RivScale;

        const FVector2D RivetCenters[4] = {
            FVector2D(X + Off + RivR, Y + Off + RivR),
            FVector2D(X + W - Off - RivR, Y + Off + RivR),
            FVector2D(X + Off + RivR, Y + H - Off - RivR),
            FVector2D(X + W - Off - RivR, Y + H - Off - RivR)
        };

        const FLinearColor RivCollarCol = CohSRGB(0x16, 0x19, 0x1D, 0.96f);
        const FLinearColor RivCapCol    = CohSRGB(0x5E, 0x64, 0x6B, 0.98f);
        const FLinearColor RivGlintCol  = CohSRGB(0xAE, 0xB4, 0xBA, 0.96f);
        for (const FVector2D& RC : RivetCenters)
        {
            // Dark recessed socket ring + directional cast shadow
            DrawFilledCircle(Canvas, RC.X + 0.7f, RC.Y + 0.9f, RivR + 1.4f, OuterGroove, 14);
            DrawFilledCircle(Canvas, RC.X, RC.Y, RivR + 0.8f, RivCollarCol, 14);
            if (IsTextureReadyForCanvas(Tex.Rivet))
            {
                DrawTex(Canvas, Tex.Rivet, RC.X - RivR, RC.Y - RivR, RivSz, RivSz, FLinearColor(0.96f, 0.95f, 0.91f, 0.96f));
            }
            else
            {
                DrawFilledCircle(Canvas, RC.X, RC.Y, RivR, RivCapCol, 14);
            }
            // Crisp top-left specular metallic highlight dot
            DrawFilledCircle(Canvas, RC.X - RivR * 0.30f, RC.Y - RivR * 0.30f, FMath::Max(1.2f, RivR * 0.38f), RivGlintCol, 10);
        }
    }
}

void FWW3CohHudDraw::DrawInsetBox(UCanvas* Canvas, float X, float Y, float W, float H, const FLinearColor& Fill)
{
    if (!Canvas || W <= 1.f || H <= 1.f) return;
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, W, H, Fill);
    // Deep machined sunken steel bevel: #090B0D top/left shadow, #3E444B warm steel-grey bottom/right seam
    const FLinearColor& Sh = CohOuterGrooveCol();
    const FLinearColor& Hi = CohInnerDividerCol();
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y, X + W, Y, Sh, 2.0f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y, X, Y + H, Sh, 2.0f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y + H, X + W, Y + H, Hi, 1.2f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + W, Y, X + W, Y + H, Hi, 1.2f);
}

void FWW3CohHudDraw::DrawCooldownSweep(UCanvas* Canvas, float X, float Y, float W, float H, float RemainingFrac01)
{
    if (!Canvas || RemainingFrac01 <= 0.005f || W <= 2.f || H <= 2.f) return;
    const float Frac = FMath::Clamp(RemainingFrac01, 0.f, 1.f);

    if (!IsTextureReadyForCanvas(Canvas->DefaultTexture))
    {
        // Fallback: vertical dark curtain sweep
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, W, H * Frac, FLinearColor(0.02f, 0.02f, 0.03f, 0.68f));
        return;
    }

    const FTextureResource* WhiteRes = Canvas->DefaultTexture->GetResource();
    const float CX = X + W * 0.5f;
    const float CY = Y + H * 0.5f;
    const float MaxR = FMath::Max(W, H) * 0.75f;
    const int32 Steps = 24;
    const int32 ActiveSteps = FMath::Clamp(FMath::CeilToInt(Steps * Frac), 1, Steps);
    const FLinearColor SweepCol(0.01f, 0.015f, 0.02f, 0.72f);

    TArray<FCanvasUVTri> Tris;
    Tris.Reserve(ActiveSteps);
    for (int32 i = 0; i < ActiveSteps; ++i)
    {
        const float A0 = -PI * 0.5f + (2.f * PI * static_cast<float>(i)) / static_cast<float>(Steps);
        const float A1 = -PI * 0.5f + (2.f * PI * FMath::Min(static_cast<float>(i + 1), Steps * Frac)) / static_cast<float>(Steps);
        const FVector2D P0(FMath::Clamp(CX + FMath::Cos(A0) * MaxR, X, X + W), FMath::Clamp(CY + FMath::Sin(A0) * MaxR, Y, Y + H));
        const FVector2D P1(FMath::Clamp(CX + FMath::Cos(A1) * MaxR, X, X + W), FMath::Clamp(CY + FMath::Sin(A1) * MaxR, Y, Y + H));
        FCanvasUVTri& Tri = Tris.AddDefaulted_GetRef();
        Tri.V0_Pos = FVector2D(CX, CY); Tri.V0_UV = FVector2D::ZeroVector; Tri.V0_Color = SweepCol;
        Tri.V1_Pos = P0;                Tri.V1_UV = FVector2D::ZeroVector; Tri.V1_Color = SweepCol;
        Tri.V2_Pos = P1;                Tri.V2_UV = FVector2D::ZeroVector; Tri.V2_Color = SweepCol;
    }
    if (Tris.Num() > 0)
    {
        FCanvasTriangleItem Item(Tris, WhiteRes);
        Item.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Item);
    }

    // Crisp leading clock-hand edge
    const float HandA = -PI * 0.5f + 2.f * PI * Frac;
    const FVector2D HandEnd(FMath::Clamp(CX + FMath::Cos(HandA) * MaxR, X, X + W),
                            FMath::Clamp(CY + FMath::Sin(HandA) * MaxR, Y, Y + H));
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, CX, CY, HandEnd.X, HandEnd.Y, FLinearColor(0.95f, 0.80f, 0.34f, 0.88f), 1.3f);
}

bool FWW3CohHudDraw::DrawCohButton(UCanvas* Canvas, float X, float Y, float W, float H,
                                   const FVector2D& MousePos, const FWW3CohHudTexSet& Tex,
                                   UTexture2D* IconTex, const FString& FallbackLabel,
                                   const FString& Hotkey, const FString& BottomTag,
                                   bool bEnabled, bool bActive, bool bPulseReady,
                                   float CooldownFrac01, const FLinearColor& AccentColor,
                                   float Scale, const FString& LockTag, float RealTimeSec,
                                   const FLinearColor& IconCategoryTint)
{
    if (!Canvas || W <= 4.f || H <= 4.f) return false;
    (void)AccentColor;
    const bool bHover = (MousePos.X >= X && MousePos.X <= X + W && MousePos.Y >= Y && MousePos.Y <= Y + H);
    const float S = FMath::Clamp(Scale, 0.65f, 2.2f);
    const bool bHasCatTint =
        !FMath::IsNearlyEqual(IconCategoryTint.R, 1.f, 0.02f) ||
        !FMath::IsNearlyEqual(IconCategoryTint.G, 1.f, 0.02f) ||
        !FMath::IsNearlyEqual(IconCategoryTint.B, 1.f, 0.02f);

    // Crisp dark steel-slate inset behind command icons (#24292E enabled, #121518 locked) so icons pop sharply!
    const FLinearColor SlotBacking = bEnabled ? CohBtnSlateEnabled() : CohBtnSlateLocked();
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 1.f, Y + 1.f, FMath::Max(1.f, W - 2.f), FMath::Max(1.f, H - 2.f), SlotBacking);

    UTexture2D* BgTex = bActive ? Tex.BtnPressed : (bHover ? Tex.BtnHover : Tex.BtnNormal);
    if (IsTextureReadyForCanvas(BgTex))
    {
        const FLinearColor Tint = bEnabled
            ? FLinearColor(0.95f, 0.94f, 0.90f, 0.52f)
            : FLinearColor(0.48f, 0.48f, 0.46f, 0.42f);
        DrawTex(Canvas, BgTex, X + 1.f, Y + 1.f, FMath::Max(1.f, W - 2.f), FMath::Max(1.f, H - 2.f), Tint);
    }
    else if (bHover || bActive)
    {
        const FLinearColor StateOverlay = bActive
            ? CohSRGB(0x16, 0x19, 0x1D, 0.55f)
            : CohSRGB(0x36, 0x3C, 0x42, 0.48f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 1.f, Y + 1.f, FMath::Max(1.f, W - 2.f), FMath::Max(1.f, H - 2.f), StateOverlay);
    }

    // Subtle vertical tactical category gradient backing inside the button so unit, building, strike & stance icons pop immediately
    if (bHasCatTint && H >= 20.f)
    {
        const float CatR = FMath::Clamp(IconCategoryTint.R, 0.f, 1.f);
        const float CatG = FMath::Clamp(IconCategoryTint.G, 0.f, 1.f);
        const float CatB = FMath::Clamp(IconCategoryTint.B, 0.f, 1.f);
        const float InnerW = FMath::Max(1.f, W - 4.f);
        const float InnerH = FMath::Max(2.f, H - 4.f);
        const float TopGradH = InnerH * 0.54f;
        const float BotGradH = FMath::Max(1.f, InnerH - TopGradH);
        const float TopAlpha = bEnabled ? 0.24f : 0.11f;
        const float BotAlpha = bEnabled ? 0.11f : 0.05f;
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 2.f, Y + 2.f, InnerW, TopGradH,
            FLinearColor(CatR, CatG, CatB, TopAlpha));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 2.f, Y + 2.f + TopGradH, InnerW, BotGradH,
            FLinearColor(CatR * 0.72f, CatG * 0.72f, CatB * 0.72f, BotAlpha));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 2.f, Y + 2.f, InnerW, 2.f,
            FLinearColor(CatR * 0.94f, CatG * 0.94f, CatB * 0.94f, bEnabled ? 0.86f : 0.38f));
    }

    // Full-bleed HD 256x256 unit/ability icon cleanly at full vibrant contrast (never blown out > 1.18x; 0.62 when locked)
    const float IconPad = FMath::Max(2.f, FMath::RoundToFloat(2.5f * S));
    if (IsTextureReadyForCanvas(IconTex))
    {
        const float IconDim = FMath::Max(8.f, FMath::Min(W - IconPad * 2.f, H - IconPad * 2.f));
        const float IconX = X + (W - IconDim) * 0.5f;
        const float IconY = Y + (H - IconDim) * 0.5f;
        const float HoverLift = (bEnabled && bHover) ? 0.05f : 0.0f;
        FLinearColor IconTint;
        if (bEnabled)
        {
            if (bHasCatTint)
            {
                const float ModR = FMath::Lerp(1.0f, FMath::Clamp(IconCategoryTint.R, 0.82f, 1.08f), 0.30f);
                const float ModG = FMath::Lerp(1.0f, FMath::Clamp(IconCategoryTint.G, 0.82f, 1.08f), 0.30f);
                const float ModB = FMath::Lerp(1.0f, FMath::Clamp(IconCategoryTint.B, 0.82f, 1.08f), 0.30f);
                IconTint = FLinearColor(
                    FMath::Min(1.18f, (1.12f + HoverLift) * ModR),
                    FMath::Min(1.16f, (1.10f + HoverLift) * ModG),
                    FMath::Min(1.14f, (1.08f + HoverLift) * ModB),
                    1.0f);
            }
            else
            {
                IconTint = FLinearColor(1.12f + HoverLift, 1.10f + HoverLift, 1.08f + HoverLift, 1.0f);
            }
        }
        else
        {
            IconTint = FLinearColor(0.62f, 0.62f, 0.60f, 0.94f);
        }
        DrawTex(Canvas, IconTex, IconX, IconY, IconDim, IconDim, IconTint);
    }
    else if (!FallbackLabel.IsEmpty())
    {
        const float FScale = FMath::Clamp(0.86f * S, 0.80f, 1.24f);
        const FString Short = TruncateCrispSmallText(Canvas, FallbackLabel.ToUpper(), W - 6.f, FScale);
        const FVector2D Sz = MeasureCrispSmallText(Canvas, Short, FScale);
        const FLinearColor TxtCol = bEnabled
            ? CohSRGB(0xFA, 0xF8, 0xF0, 1.0f)
            : FLinearColor(0.74f, 0.74f, 0.72f, 0.94f);
        DrawCrispSmallText(Canvas, Short, X + W * 0.5f, Y + (H - Sz.Y) * 0.5f, TxtCol, FScale, true, true);
    }

    // Bottom subtle weathered brass accent bar for ready / active / hovered state (never cyan!)
    if (bActive || bHover || bPulseReady)
    {
        const float Pulse = bPulseReady ? (0.55f + 0.45f * FMath::Sin(RealTimeSec * 4.2f)) : 1.f;
        const FLinearColor BrassAcc = CohWeatheredBrassCol();
        const FLinearColor BarCol = bActive
            ? CohSRGB(0xC6, 0xA6, 0x5E, 0.98f)
            : FLinearColor(BrassAcc.R, BrassAcc.G, BrassAcc.B, (bHover ? 0.95f : 0.72f) * Pulse);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 2.f, Y + H - 3.f, FMath::Max(1.f, W - 4.f), 2.f, BarCol);
        if (bPulseReady)
        {
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + 1.5f, Y + 1.5f, X + W - 1.5f, Y + 1.5f, BarCol, 1.3f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + 1.5f, Y + 1.5f, X + 1.5f, Y + H - 1.5f, BarCol, 1.1f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + W - 1.5f, Y + 1.5f, X + W - 1.5f, Y + H - 1.5f, BarCol, 1.1f);
        }
    }

    // Cooldown clock sweep
    if (CooldownFrac01 > 0.005f)
    {
        DrawCooldownSweep(Canvas, X + 2.f, Y + 2.f, W - 4.f, H - 4.f, CooldownFrac01);
    }

    // Light tech-lock tint (keeps locked full-bleed icons clearly legible at 0.68 brightness)
    if (!LockTag.IsEmpty())
    {
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 2.f, Y + 2.f, W - 4.f, H - 4.f, FLinearColor(0.05f, 0.015f, 0.015f, 0.14f));
    }

    // Heavy cast gunmetal steel & weathered brass bevel rim on every button (ZERO cyan wireframe!)
    {
        const FLinearColor RimTop = bHover
            ? CohSRGB(0xC8, 0xAA, 0x64, 0.98f)
            : (bActive ? CohWeatheredBrassCol() : (bEnabled ? CohMachinedBevelHi() : CohInnerDividerCol()));
        const FLinearColor& RimBot = CohDeepShadowCol();
        const FLinearColor& RimOuter = CohOuterGrooveCol();
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y, X + W, Y, RimOuter, 1.8f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y, X, Y + H, RimOuter, 1.8f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + 1.3f, Y + 1.3f, X + W - 1.3f, Y + 1.3f, RimTop, bHover ? 2.0f : 1.4f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + 1.3f, Y + 1.3f, X + 1.3f, Y + H - 1.3f, RimTop, 1.3f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y + H, X + W, Y + H, RimBot, 2.0f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + W, Y, X + W, Y + H, RimBot, 1.9f);
    }

    const bool bCompactCorners = (H <= 44.f);
    const float MaxPillH = H * 0.38f;
    auto FitCornerScale = [&](const FString& Txt, float BaseScale) -> float
    {
        float Eff = bCompactCorners ? FMath::Clamp(0.66f * S, 0.56f, 1.05f) : BaseScale;
        for (int32 Step = 0; Step < 3; ++Step)
        {
            const FVector2D Sz = MeasureCrispSmallText(Canvas, Txt, Eff);
            if (static_cast<float>(Sz.Y) <= MaxPillH - 1.f || Eff <= 0.56f)
            {
                break;
            }
            Eff = FMath::Max(0.56f, Eff * 0.85f);
        }
        return Eff;
    };

    // Compact top-left hotkey pill overlaid cleanly on corner of full-bleed icon (bright gold #FFE47A on rgba(8,10,14,0.92))
    float HotkeyBoxW = 0.f;
    if (!Hotkey.IsEmpty())
    {
        const float HkScale = FitCornerScale(Hotkey, FMath::Clamp(0.82f * S, 0.78f, 1.16f));
        const float MaxHkW = LockTag.IsEmpty() ? FMath::Max(12.f, W - 4.f) : FMath::Max(12.f, (W - 6.f) * 0.48f);
        const FString SafeHotkey = TruncateCrispSmallText(Canvas, Hotkey, FMath::Max(8.f, MaxHkW - 4.f), HkScale);
        const FVector2D HkSz = MeasureCrispSmallText(Canvas, SafeHotkey, HkScale);
        const float BoxW = FMath::Min(MaxHkW, static_cast<float>(HkSz.X) + 5.f);
        const float BoxH = FMath::Min(MaxPillH, FMath::Max(12.f, static_cast<float>(HkSz.Y) + 1.f));
        HotkeyBoxW = BoxW;
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 2.f, Y + 2.f, BoxW, BoxH, CohSRGB(8, 10, 14, 0.92f));
        const float HkTextY = Y + 2.f + FMath::Max(1.f, (BoxH - static_cast<float>(HkSz.Y)) * 0.5f);
        DrawCrispSmallText(Canvas, SafeHotkey, X + 2.f + BoxW * 0.5f, HkTextY,
            CohSRGB(0xFF, 0xE4, 0x7A, 1.0f), HkScale, true, true);
    }

    // Compact top-right tech-lock corner pill (T2 / T3: bright coral-white #FF8C78 on dark crimson rgba(42,8,8,0.94) + #E05242 rim)
    if (!LockTag.IsEmpty())
    {
        const float LScale = FitCornerScale(LockTag, FMath::Clamp(0.80f * S, 0.76f, 1.12f));
        const float MaxLockW = Hotkey.IsEmpty() ? FMath::Max(12.f, W - 4.f) : FMath::Max(12.f, W - 6.f - HotkeyBoxW);
        const FString SafeLock = TruncateCrispSmallText(Canvas, LockTag, FMath::Max(8.f, MaxLockW - 4.f), LScale);
        const FVector2D LSz = MeasureCrispSmallText(Canvas, SafeLock, LScale);
        const float PillW = FMath::Min(MaxLockW, static_cast<float>(LSz.X) + 5.f);
        const float PillH = FMath::Min(MaxPillH, FMath::Max(12.f, static_cast<float>(LSz.Y) + 1.f));
        const float PillX = X + W - PillW - 2.f;
        const float PillY = Y + 2.f;
        const FLinearColor PillBg = CohSRGB(42, 8, 8, 0.94f);
        const FLinearColor PillRim = CohSRGB(0xE0, 0x52, 0x42, 0.98f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, PillX, PillY, PillW, PillH, PillBg);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, PillX, PillY, PillX + PillW, PillY, PillRim, 1.0f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, PillX, PillY + PillH, PillX + PillW, PillY + PillH, PillRim, 1.0f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, PillX, PillY, PillX, PillY + PillH, PillRim, 1.0f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, PillX + PillW, PillY, PillX + PillW, PillY + PillH, PillRim, 1.0f);
        const float LockTextY = PillY + FMath::Max(1.f, (PillH - static_cast<float>(LSz.Y)) * 0.5f);
        DrawCrispSmallText(Canvas, SafeLock, PillX + PillW * 0.5f, LockTextY,
            CohSRGB(0xFF, 0x8C, 0x78, 1.0f), LScale, true, true);
    }

    // Compact bottom-right price / status pill (#FAF8F0 affordable, #FF9470 locked/unaffordable/SILO on rgba(8,10,14,0.92))
    if (!BottomTag.IsEmpty())
    {
        const float BtScale = FitCornerScale(BottomTag, FMath::Clamp(0.82f * S, 0.78f, 1.16f));
        const float MaxBtW = FMath::Max(16.f, W - 4.f);
        const FString SafeTag = TruncateCrispSmallText(Canvas, BottomTag, FMath::Max(10.f, MaxBtW - 4.f), BtScale);
        const FVector2D BtSz = MeasureCrispSmallText(Canvas, SafeTag, BtScale);
        const float PillW = FMath::Min(MaxBtW, static_cast<float>(BtSz.X) + 6.f);
        const float BarH = FMath::Min(MaxPillH, FMath::Max(12.f, static_cast<float>(BtSz.Y) + 1.f));
        const float PillX = X + W - 2.f - PillW;
        const float BY = Y + H - BarH - 2.f;
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, PillX, BY, PillW, BarH, CohSRGB(8, 10, 14, 0.92f));
        const FLinearColor TagCol = (CooldownFrac01 > 0.005f)
            ? CohSRGB(0xFF, 0xE0, 0x66, 1.0f)
            : (bEnabled ? CohSRGB(0xFA, 0xF8, 0xF0, 1.0f) : CohSRGB(0xFF, 0x94, 0x70, 1.0f));
        const float BtTextY = BY + FMath::Max(1.f, (BarH - static_cast<float>(BtSz.Y)) * 0.5f);
        DrawCrispSmallText(Canvas, SafeTag, PillX + PillW * 0.5f, BtTextY, TagCol, BtScale, true, true);
    }

    return bHover;
}

void FWW3CohHudDraw::DrawCrispSmallText(UCanvas* Canvas, const FString& Text, float X, float Y,
                                        const FLinearColor& Color, float Scale, bool bCentered, bool bBoldShadow)
{
    if (!Canvas || Text.IsEmpty() || Color.A <= 0.01f) return;
    UFont* Font = nullptr;
    float EffScale = 1.f;
    ResolveCrispFontAndScale(Scale, Font, EffScale);
    if (!Font) return;

    const float RX = FMath::RoundToFloat(X);
    const float RY = FMath::RoundToFloat(Y);
    const FText Txt = FText::FromString(Text);

    if (bBoldShadow)
    {
        const FLinearColor ShCol(0.005f, 0.006f, 0.008f, FMath::Clamp(Color.A * 0.96f, 0.f, 1.f));
        const FVector2D Offsets[5] = {
            FVector2D(-1.f, 0.f), FVector2D(1.f, 0.f), FVector2D(0.f, -1.f), FVector2D(0.f, 1.f), FVector2D(1.f, 1.f)
        };
        for (const FVector2D& D : Offsets)
        {
            FCanvasTextItem ShItem(FVector2D(RX + D.X, RY + D.Y), Txt, Font, ShCol);
            ShItem.Scale = FVector2D(EffScale, EffScale);
            ShItem.bCentreX = bCentered;
            Canvas->DrawItem(ShItem);
        }
    }

    FCanvasTextItem MainItem(FVector2D(RX, RY), Txt, Font, Color);
    MainItem.Scale = FVector2D(EffScale, EffScale);
    MainItem.bCentreX = bCentered;
    if (!bBoldShadow)
    {
        MainItem.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.96f), FVector2D(1.f, 1.f));
    }
    Canvas->DrawItem(MainItem);
}

FVector2D FWW3CohHudDraw::MeasureCrispSmallText(UCanvas* Canvas, const FString& Text, float Scale)
{
    if (!Canvas || Text.IsEmpty()) return FVector2D::ZeroVector;
    UFont* Font = nullptr;
    float EffScale = 1.f;
    ResolveCrispFontAndScale(Scale, Font, EffScale);
    if (!Font) return FVector2D(Text.Len() * 6.5f * EffScale, 12.f * EffScale);

    float XL = 0.f, YL = 0.f;
    Canvas->TextSize(Font, Text, XL, YL, EffScale, EffScale);
    return FVector2D(XL, YL);
}

FString FWW3CohHudDraw::TruncateCrispSmallText(UCanvas* Canvas, const FString& Text, float MaxWidthPx, float Scale)
{
    if (!Canvas || Text.IsEmpty() || MaxWidthPx <= 4.f) return Text;
    if (MeasureCrispSmallText(Canvas, Text, Scale).X <= MaxWidthPx) return Text;

    static const FString Ellipsis(TEXT(".."));
    int32 Lo = 1;
    int32 Hi = Text.Len();
    int32 Best = 1;
    while (Lo <= Hi)
    {
        const int32 Mid = (Lo + Hi) / 2;
        const FString Candidate = Text.Left(Mid).TrimEnd() + Ellipsis;
        if (MeasureCrispSmallText(Canvas, Candidate, Scale).X <= MaxWidthPx)
        {
            Best = Mid;
            Lo = Mid + 1;
        }
        else
        {
            Hi = Mid - 1;
        }
    }
    return Text.Left(Best).TrimEnd() + Ellipsis;
}

void FWW3CohHudDraw::DrawRepairWrenchIcon(UCanvas* Canvas, float CenterX, float CenterY, float Size, float Pulse01)
{
    if (!Canvas || Size <= 5.f) return;

    const float R = Size * 0.5f;
    const FLinearColor DarkOutline(0.015f, 0.015f, 0.02f, 0.96f);
    const FLinearColor BadgeBg(0.05f, 0.04f, 0.02f, 0.86f);
    const FLinearColor AmberBase = CohSRGB(0xFF, 0xB8, 0x2E, 1.0f);
    const FLinearColor AmberHot  = CohSRGB(0xFF, 0xDC, 0x6A, 1.0f);
    const FLinearColor WrenchCol = FMath::Lerp(AmberBase, AmberHot, FMath::Clamp(Pulse01, 0.f, 1.f));

    // Compact dark backing medallion with subtle amber rim so the wrench pops over bright desert sand (ref6)
    DrawFilledCircle(Canvas, CenterX, CenterY, R + 1.5f, DarkOutline, 16);
    DrawFilledCircle(Canvas, CenterX, CenterY, R + 0.3f, BadgeBg, 16);

    auto StrokeWrench = [&](const FVector2D& A, const FVector2D& B, float Thick)
    {
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, A.X, A.Y + 0.6f, B.X, B.Y + 0.6f, DarkOutline, Thick + 1.8f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, A.X, A.Y, B.X, B.Y, WrenchCol, Thick);
    };

    // Diagonal shaft from bottom-left handle to top-right open C-jaw head
    const FVector2D Handle(CenterX - R * 0.56f, CenterY + R * 0.56f);
    const FVector2D Neck(CenterX + R * 0.14f, CenterY - R * 0.14f);
    StrokeWrench(Handle, Neck, FMath::Clamp(Size * 0.18f, 2.0f, 3.4f));

    // Rounded handle end eyelet
    DrawFilledCircle(Canvas, Handle.X, Handle.Y, FMath::Max(1.8f, R * 0.24f), DarkOutline, 10);
    DrawFilledCircle(Canvas, Handle.X, Handle.Y, FMath::Max(1.2f, R * 0.16f), WrenchCol, 10);

    // Classic open-end C-jaw spanner tines angled at 45 degrees top-right
    const FVector2D JawBaseA(CenterX - R * 0.02f, CenterY - R * 0.42f);
    const FVector2D JawTipA (CenterX + R * 0.36f, CenterY - R * 0.68f);
    const FVector2D JawBaseB(CenterX + R * 0.42f, CenterY + R * 0.02f);
    const FVector2D JawTipB (CenterX + R * 0.68f, CenterY - R * 0.36f);
    const float JawThick = FMath::Clamp(Size * 0.15f, 1.7f, 2.8f);
    StrokeWrench(Neck, JawBaseA, JawThick);
    StrokeWrench(JawBaseA, JawTipA, JawThick);
    StrokeWrench(Neck, JawBaseB, JawThick);
    StrokeWrench(JawBaseB, JawTipB, JawThick);
}

void FWW3CohHudDraw::DrawCohTooltip(UCanvas* Canvas, const FWW3CohHudTexSet& Tex,
                                    float X, float Y, float W, float H,
                                    const FString& Title, const FString& CostHotkeyLine,
                                    const FString& Desc1, const FString& Desc2,
                                    const FLinearColor& Accent, float Scale)
{
    if (!Canvas || W <= 20.f || H <= 20.f) return;
    const float S = FMath::Clamp(Scale, 0.72f, 2.0f);

    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 2.f, Y + 3.f, W, H, FLinearColor(0.f, 0.f, 0.f, 0.65f));
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, W, H, CohSRGB(10, 12, 16, 0.97f));
    if (IsTextureReadyForCanvas(Tex.TooltipBg))
    {
        DrawTex(Canvas, Tex.TooltipBg, X, Y, W, H, FLinearColor(0.75f, 0.76f, 0.78f, 0.35f));
    }
    const FLinearColor BrassTop = CohSRGB(0xD8, 0xB4, 0x52, 0.98f);
    const FLinearColor SteelRim = CohSRGB(0x52, 0x5A, 0x64, 0.95f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y, X + W, Y, BrassTop, 1.8f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y + H, X + W, Y + H, SteelRim, 1.2f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y, X, Y + H, SteelRim, 1.2f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X + W, Y, X + W, Y + H, SteelRim, 1.2f);
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, 2.5f, BrassTop);

    const float PadX = FMath::RoundToFloat(11.f * S);
    const float InnerW = FMath::Max(40.f, W - PadX * 2.f);
    float CurY = Y + FMath::RoundToFloat(7.f * S);

    const float TScale = FMath::Clamp(0.88f * S, 0.70f, 1.58f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Title, InnerW, TScale),
        X + PadX, CurY, Accent, TScale);
    CurY += FMath::RoundToFloat(21.f * S);

    if (!CostHotkeyLine.IsEmpty())
    {
        const float MScale = FMath::Clamp(0.78f * S, 0.62f, 1.38f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, CostHotkeyLine, InnerW, MScale),
            X + PadX, CurY, CohSRGB(0xFF, 0xE4, 0x7A, 1.0f), MScale);
        CurY += FMath::RoundToFloat(18.f * S);
    }

    const float DScale = FMath::Clamp(0.76f * S, 0.60f, 1.34f);
    if (!Desc1.IsEmpty())
    {
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Desc1, InnerW, DScale),
            X + PadX, CurY, CohSRGB(0xF5, 0xF3, 0xEB, 1.0f), DScale);
        CurY += FMath::RoundToFloat(17.f * S);
    }
    if (!Desc2.IsEmpty() && CurY + 13.f * S <= Y + H)
    {
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Desc2, InnerW, DScale),
            X + PadX, CurY, CohSRGB(0xDC, 0xE2, 0xE8, 0.96f), DScale);
    }
}

FVector2D FWW3CohHudDraw::WorldToCircularMinimap(const FWW3CohHudLayout& Layout, float WorldExtentUU, const FVector& WorldLoc)
{
    const float InvExt = 1.f / FMath::Max(1.f, WorldExtentUU);
    // North-Up base normalized coords in [-1, 1] inside the inscribed square of radius MinimapInnerRadius * 0.96
    const float NX = FMath::Clamp(WorldLoc.Y * InvExt * 2.f, -1.f, 1.f);
    const float NY = FMath::Clamp(-WorldLoc.X * InvExt * 2.f, -1.f, 1.f);
    const float Rad = FMath::DegreesToRadians(Layout.MinimapTiltDeg);
    const float CosT = FMath::Cos(Rad);
    const float SinT = FMath::Sin(Rad);
    const float RX = NX * CosT - NY * SinT;
    const float RY = NX * SinT + NY * CosT;
    return Layout.MinimapCenter + FVector2D(RX, RY) * Layout.MinimapInnerRadius;
}

bool FWW3CohHudDraw::CircularMinimapToWorld(const FWW3CohHudLayout& Layout, float WorldExtentUU,
                                            const FVector2D& ScreenPt, FVector& OutWorld)
{
    const FVector2D Delta = ScreenPt - Layout.MinimapCenter;
    if (Delta.SizeSquared() > Layout.MinimapInnerRadius * Layout.MinimapInnerRadius)
    {
        return false;
    }
    const float InvR = 1.f / FMath::Max(1.f, Layout.MinimapInnerRadius);
    const float RX = Delta.X * InvR;
    const float RY = Delta.Y * InvR;
    const float Rad = FMath::DegreesToRadians(-Layout.MinimapTiltDeg);
    const float CosT = FMath::Cos(Rad);
    const float SinT = FMath::Sin(Rad);
    const float NX = FMath::Clamp(RX * CosT - RY * SinT, -1.f, 1.f);
    const float NY = FMath::Clamp(RX * SinT + RY * CosT, -1.f, 1.f);
    OutWorld.X = -NY * 0.5f * WorldExtentUU;
    OutWorld.Y = NX * 0.5f * WorldExtentUU;
    OutWorld.Z = 0.f;
    return true;
}

void FWW3CohHudDraw::GatherSectorPolygons(UWorld* World, AWW3GameMode* GM,
                                          const UWW3TownEconomySubsystem* TownSys,
                                          const UWW3TerritorySubsystem* Terr,
                                          float WorldExtentUU,
                                          TArray<FWW3CohSectorPoly>& OutSectors)
{
    OutSectors.Reset();
    if (!World) return;

    // 1. Prefer authored AWW3SectorVolume actors (with live ownership synced from TownSys via GM->FindAuthoredSectorForTown)
    bool bFoundAuthored = false;
    for (TActorIterator<AWW3SectorVolume> It(World); It; ++It)
    {
        AWW3SectorVolume* Vol = *It;
        if (!IsValid(Vol)) continue;
        bFoundAuthored = true;

        FWW3CohSectorPoly Poly;
        Poly.CenterWorld = Vol->GetActorLocation();
        Poly.OwnerTeam = Vol->InitialOwnerTeam;
        Poly.bVictoryPoint = Vol->bVictoryPoint;

        const FTransform Xf = Vol->GetActorTransform();
        if (Vol->Shape == EWW3SectorShape::Polygon && Vol->PolygonPointsLocal.Num() >= 3)
        {
            for (const FVector2D& Pt : Vol->PolygonPointsLocal)
            {
                Poly.WorldVerts.Add(Xf.TransformPosition(FVector(Pt.X, Pt.Y, 0.f)));
            }
        }
        else
        {
            // Chamfer & subtly tilt box sector bounds into a guaranteed-convex 7-8 vertex organic CoH military territory polygon
            const float EX = FMath::Max(200.f, Vol->BoxExtent.X) * 1.04f;
            const float EY = FMath::Max(200.f, Vol->BoxExtent.Y) * 1.04f;

            uint32 Seed = GetTypeHash(Vol->SectorId.IsNone() ? Vol->GetFName() : Vol->SectorId);
            Seed ^= static_cast<uint32>(FMath::RoundToInt(Poly.CenterWorld.X * 0.01f)) * 2654435761u;
            Seed ^= static_cast<uint32>(FMath::RoundToInt(Poly.CenterWorld.Y * 0.01f)) * 2246822519u;
            auto NextHash01 = [&Seed]() -> float
            {
                Seed ^= Seed << 13;
                Seed ^= Seed >> 17;
                Seed ^= Seed << 5;
                return static_cast<float>(Seed & 0xFFFFu) / 65535.f;
            };

            // Subtle non-zero tactical angle offset (+/- 5.5..11.5 deg) so minimap zones never read as axis-aligned CAD squares
            const float TiltSign = (NextHash01() >= 0.5f) ? 1.f : -1.f;
            const float TiltRad = FMath::DegreesToRadians(TiltSign * FMath::Lerp(5.5f, 11.5f, NextHash01()));
            const float CosA = FMath::Cos(TiltRad);
            const float SinA = FMath::Sin(TiltRad);
            auto RotLocal = [&](float LX, float LY) -> FVector2D
            {
                return FVector2D(LX * CosA - LY * SinA, LX * SinA + LY * CosA);
            };

            const FVector2D BaseCorners[4] = {
                RotLocal(-EX, -EY),
                RotLocal( EX, -EY),
                RotLocal( EX,  EY),
                RotLocal(-EX,  EY)
            };

            // Optional 1 sharp tactical corner vs 3 chamfered corners (7 verts) or all 4 chamfered asymmetrically (8 verts)
            const int32 SharpCornerIdx = (NextHash01() > 0.42f) ? static_cast<int32>(Seed & 3u) : -1;
            Poly.WorldVerts.Reserve(8);
            for (int32 ci = 0; ci < 4; ++ci)
            {
                const FVector2D& Cur = BaseCorners[ci];
                if (ci == SharpCornerIdx)
                {
                    Poly.WorldVerts.Add(Xf.TransformPosition(FVector(Cur.X, Cur.Y, 0.f)));
                    continue;
                }
                const FVector2D& Prev = BaseCorners[(ci + 3) % 4];
                const FVector2D& Next = BaseCorners[(ci + 1) % 4];
                // Asymmetric chamfer cuts (guaranteed <= 0.36 each so adjacent cuts never cross and convexity is strictly preserved)
                const float ChamferIn  = FMath::Lerp(0.15f, 0.34f, NextHash01());
                const float ChamferOut = FMath::Lerp(0.15f, 0.34f, NextHash01());
                const FVector2D PIn  = FMath::Lerp(Cur, Prev, ChamferIn);
                const FVector2D POut = FMath::Lerp(Cur, Next, ChamferOut);
                Poly.WorldVerts.Add(Xf.TransformPosition(FVector(PIn.X,  PIn.Y,  0.f)));
                Poly.WorldVerts.Add(Xf.TransformPosition(FVector(POut.X, POut.Y, 0.f)));
            }
        }

        if (GM && TownSys)
        {
            for (const FWW3TownRecord& Town : TownSys->GetTowns())
            {
                const AWW3GameMode::FWW3AuthoredSectorMeta* Meta = GM->FindAuthoredSectorForTown(Town.TownId);
                if (Meta && (Meta->SectorActor.Get() == Vol || (!Vol->SectorId.IsNone() && Meta->SectorId == Vol->SectorId)))
                {
                    Poly.OwnerTeam = Town.OwnerTeam;
                    Poly.CapturingTeam = Town.CapturingTeam;
                    Poly.CaptureProgress = Town.CaptureProgress;
                    Poly.bRazed = Town.bRazed;
                    Poly.bVictoryPoint = Poly.bVictoryPoint || Meta->bVictoryPoint;
                    break;
                }
            }
        }
        OutSectors.Add(MoveTemp(Poly));
    }

    if (bFoundAuthored) return;

    // 2. Fallback for procedural/legacy maps: octagonal territory cells around Towns (or Capturables)
    constexpr int32 OctSides = 12;
    const float DefaultR = FMath::Clamp(WorldExtentUU * 0.095f, 1600.f, 3800.f);
    if (TownSys && TownSys->GetTowns().Num() > 0)
    {
        for (const FWW3TownRecord& Town : TownSys->GetTowns())
        {
            FWW3CohSectorPoly Poly;
            Poly.CenterWorld = Town.Location;
            Poly.OwnerTeam = Town.OwnerTeam;
            Poly.CapturingTeam = Town.CapturingTeam;
            Poly.CaptureProgress = Town.CaptureProgress;
            Poly.bRazed = Town.bRazed;
            Poly.bVictoryPoint = true;
            const float R = FMath::Clamp(Town.SupplyRadiusUU * 0.72f, 1400.f, DefaultR * 1.4f);
            for (int32 s = 0; s < OctSides; ++s)
            {
                const float Ang = (2.f * PI * static_cast<float>(s)) / static_cast<float>(OctSides);
                Poly.WorldVerts.Add(Town.Location + FVector(FMath::Cos(Ang) * R, FMath::Sin(Ang) * R, 0.f));
            }
            OutSectors.Add(MoveTemp(Poly));
        }
    }
    else if (Terr)
    {
        for (const FWW3CapturableRecord& Site : Terr->GetCapturables())
        {
            if (Site.bDestroyed) continue;
            FWW3CohSectorPoly Poly;
            Poly.CenterWorld = Site.Location;
            Poly.OwnerTeam = Site.OwnerTeam;
            Poly.bVictoryPoint = true;
            for (int32 s = 0; s < OctSides; ++s)
            {
                const float Ang = (2.f * PI * static_cast<float>(s)) / static_cast<float>(OctSides);
                Poly.WorldVerts.Add(Site.Location + FVector(FMath::Cos(Ang) * DefaultR, FMath::Sin(Ang) * DefaultR, 0.f));
            }
            OutSectors.Add(MoveTemp(Poly));
        }
    }
}

void FWW3CohHudDraw::DrawFilledCircle(UCanvas* Canvas, float CX, float CY, float Radius,
                                      const FLinearColor& Color, int32 Segments)
{
    if (!Canvas || Radius <= 0.5f || Segments < 6) return;
    if (!IsTextureReadyForCanvas(Canvas->DefaultTexture))
    {
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, CX - Radius, CY - Radius, Radius * 2.f, Radius * 2.f, Color);
        return;
    }
    const FTextureResource* WhiteRes = Canvas->DefaultTexture->GetResource();
    TArray<FCanvasUVTri> Tris;
    Tris.Reserve(Segments);
    for (int32 i = 0; i < Segments; ++i)
    {
        const float A0 = (2.f * PI * static_cast<float>(i)) / static_cast<float>(Segments);
        const float A1 = (2.f * PI * static_cast<float>(i + 1)) / static_cast<float>(Segments);
        FCanvasUVTri& T = Tris.AddDefaulted_GetRef();
        T.V0_Pos = FVector2D(CX, CY);
        T.V1_Pos = FVector2D(CX + FMath::Cos(A0) * Radius, CY + FMath::Sin(A0) * Radius);
        T.V2_Pos = FVector2D(CX + FMath::Cos(A1) * Radius, CY + FMath::Sin(A1) * Radius);
        T.V0_UV = T.V1_UV = T.V2_UV = FVector2D::ZeroVector;
        T.V0_Color = T.V1_Color = T.V2_Color = Color;
    }
    FCanvasTriangleItem Item(Tris, WhiteRes);
    Item.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Item);
}

void FWW3CohHudDraw::DrawCircularMinimap(UCanvas* Canvas,
                                         const FWW3CohHudLayout& Layout,
                                         const FWW3CohHudTexSet& Tex,
                                         float WorldExtentUU,
                                         int32 PlayerTeam,
                                         const FVector& CameraFocusWorld,
                                         float CameraArmLength,
                                         float CameraYawDeg,
                                         float TimeSec,
                                         UTexture2D* TerrainMapTex,
                                         const UWW3FogOfWarSubsystem* FoW,
                                         const TArray<FWW3CohSectorPoly>& Sectors,
                                         const TArray<FWW3MinimapBlip>& Blips,
                                         const TArray<FWW3MinimapPing>& Pings,
                                         int32 SelectedTownId)
{
    if (!Canvas) return;

    const FVector2D C = Layout.MinimapCenter;
    const float R = Layout.MinimapInnerRadius;
    const float TiltRad = FMath::DegreesToRadians(Layout.MinimapTiltDeg);
    const float CosT = FMath::Cos(TiltRad);
    const float SinT = FMath::Sin(TiltRad);

    // 1. Dark circular backing disc
    DrawFilledCircle(Canvas, C.X, C.Y, R + 2.f, FLinearColor(0.05f, 0.055f, 0.062f, 0.98f), 40);

    // 2. Terrain texture clipped strictly to a 48-segment circular fan with matching tilt rotation
    const bool bHasTopo = IsTextureReadyForCanvas(TerrainMapTex);
    if (bHasTopo)
    {
        if (const FTextureResource* TerrainRes = TerrainMapTex->GetResource())
        {
            constexpr int32 Segs = 48;
            TArray<FCanvasUVTri> Tris;
            Tris.Reserve(Segs);
            const FLinearColor Tint(1.06f, 1.04f, 1.00f, 1.f);
            // Match WW3MinimapRenderer orientation: tex U = World.X (North=1, South=0), tex V = World.Y (West=0, East=1)
            auto ScreenOffsetToUV = [&](float UnitX, float UnitY) -> FVector2D
            {
                // Unrotate by -TiltDeg to recover North-Up normalized (NX, NY) in [-1, 1]
                const float NX = UnitX * CosT + UnitY * SinT;
                const float NY = -UnitX * SinT + UnitY * CosT;
                // Map circle unit coords gently onto square texture (0.5 ± 0.49)
                const float U = FMath::Clamp(0.5f - NY * 0.49f, 0.f, 1.f);
                const float V = FMath::Clamp(0.5f + NX * 0.49f, 0.f, 1.f);
                return FVector2D(U, V);
            };
            for (int32 i = 0; i < Segs; ++i)
            {
                const float A0 = (2.f * PI * static_cast<float>(i)) / static_cast<float>(Segs);
                const float A1 = (2.f * PI * static_cast<float>(i + 1)) / static_cast<float>(Segs);
                const float X0 = FMath::Cos(A0), Y0 = FMath::Sin(A0);
                const float X1 = FMath::Cos(A1), Y1 = FMath::Sin(A1);
                FCanvasUVTri& Tri = Tris.AddDefaulted_GetRef();
                Tri.V0_Pos = C;                         Tri.V0_UV = FVector2D(0.5f, 0.5f);      Tri.V0_Color = Tint;
                Tri.V1_Pos = C + FVector2D(X0, Y0) * R; Tri.V1_UV = ScreenOffsetToUV(X0, Y0);   Tri.V1_Color = Tint;
                Tri.V2_Pos = C + FVector2D(X1, Y1) * R; Tri.V2_UV = ScreenOffsetToUV(X1, Y1);   Tri.V2_Color = Tint;
            }
            FCanvasTriangleItem MapItem(Tris, TerrainRes);
            MapItem.BlendMode = SE_BLEND_Opaque;
            Canvas->DrawItem(MapItem);
        }
    }
    else
    {
        DrawFilledCircle(Canvas, C.X, C.Y, R, FLinearColor(0.22f, 0.20f, 0.14f, 0.98f), 40);
        // Subtle compass grid lines clipped to the circle
        const FLinearColor GridCol(0.75f, 0.72f, 0.62f, 0.12f);
        for (float Frac : { -0.5f, 0.f, 0.5f })
        {
            FVector2D A, B;
            if (ClipSegmentToCircle(C + FVector2D(-R, Frac * R), C + FVector2D(R, Frac * R), C, R, A, B))
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, A.X, A.Y, B.X, B.Y, GridCol, 1.f);
            if (ClipSegmentToCircle(C + FVector2D(Frac * R, -R), C + FVector2D(Frac * R, R), C, R, A, B))
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, A.X, A.Y, B.X, B.Y, GridCol, 1.f);
        }
    }

    // 3. Fog of War shading clipped inside the circular disc (drawn beneath territory overlays so sector colors pop cleanly like ref1/ref2/ref6)
    const FTextureResource* WhiteRes = IsTextureReadyForCanvas(Canvas->DefaultTexture) ? Canvas->DefaultTexture->GetResource() : nullptr;
    if (FoW && !FoW->bFogDisabled && WhiteRes)
    {
        const TArray<uint8>& Grid = FoW->GetGridData();
        if (Grid.Num() == UWW3FogOfWarSubsystem::GridSize * UWW3FogOfWarSubsystem::GridSize)
        {
            constexpr int32 Step = 4;
            const float HalfCellWorld = (WorldExtentUU / static_cast<float>(UWW3FogOfWarSubsystem::GridSize)) * (static_cast<float>(Step) * 0.5f);
            TArray<FCanvasUVTri> FogTris;
            FogTris.Reserve(1024);
            for (int32 gy = 0; gy < UWW3FogOfWarSubsystem::GridSize; gy += Step)
            {
                for (int32 gx = 0; gx < UWW3FogOfWarSubsystem::GridSize; gx += Step)
                {
                    const uint8 St = Grid[gy * UWW3FogOfWarSubsystem::GridSize + gx];
                    if (St == static_cast<uint8>(EWW3FoWState::Visible)) continue;
                    const float WX = ((static_cast<float>(gx + Step * 0.5f) / UWW3FogOfWarSubsystem::GridSize) - 0.5f) * WorldExtentUU;
                    const float WY = ((static_cast<float>(gy + Step * 0.5f) / UWW3FogOfWarSubsystem::GridSize) - 0.5f) * WorldExtentUU;
                    const FVector2D P00 = WorldToCircularMinimap(Layout, WorldExtentUU, FVector(WX - HalfCellWorld, WY - HalfCellWorld, 0.f));
                    const FVector2D P10 = WorldToCircularMinimap(Layout, WorldExtentUU, FVector(WX + HalfCellWorld, WY - HalfCellWorld, 0.f));
                    const FVector2D P11 = WorldToCircularMinimap(Layout, WorldExtentUU, FVector(WX + HalfCellWorld, WY + HalfCellWorld, 0.f));
                    const FVector2D P01 = WorldToCircularMinimap(Layout, WorldExtentUU, FVector(WX - HalfCellWorld, WY + HalfCellWorld, 0.f));
                    const FVector2D Center = (P00 + P10 + P11 + P01) * 0.25f;
                    if (!PointInCircle(Center, C, R - 1.5f)) continue;
                    auto ClampToDisc = [&](const FVector2D& Pt) -> FVector2D
                    {
                        const FVector2D D = Pt - C;
                        const float LenSq = D.SizeSquared();
                        const float MaxR = R - 1.0f;
                        return (LenSq > MaxR * MaxR && LenSq > 1e-4f) ? (C + D * (MaxR / FMath::Sqrt(LenSq))) : Pt;
                    };
                    const FVector2D Q00 = ClampToDisc(P00);
                    const FVector2D Q10 = ClampToDisc(P10);
                    const FVector2D Q11 = ClampToDisc(P11);
                    const FVector2D Q01 = ClampToDisc(P01);
                    const float Alpha = (St == static_cast<uint8>(EWW3FoWState::Explored)) ? 0.14f : 0.30f;
                    const FLinearColor FogCol(0.02f, 0.024f, 0.030f, Alpha);
                    FCanvasUVTri& T1 = FogTris.AddDefaulted_GetRef();
                    T1.V0_Pos = Q00; T1.V0_UV = FVector2D(0.5f, 0.5f); T1.V0_Color = FogCol;
                    T1.V1_Pos = Q10; T1.V1_UV = FVector2D(0.5f, 0.5f); T1.V1_Color = FogCol;
                    T1.V2_Pos = Q11; T1.V2_UV = FVector2D(0.5f, 0.5f); T1.V2_Color = FogCol;
                    FCanvasUVTri& T2 = FogTris.AddDefaulted_GetRef();
                    T2.V0_Pos = Q00; T2.V0_UV = FVector2D(0.5f, 0.5f); T2.V0_Color = FogCol;
                    T2.V1_Pos = Q11; T2.V1_UV = FVector2D(0.5f, 0.5f); T2.V1_Color = FogCol;
                    T2.V2_Pos = Q01; T2.V2_UV = FVector2D(0.5f, 0.5f); T2.V2_Color = FogCol;
                }
            }
            if (FogTris.Num() > 0)
            {
                FCanvasTriangleItem FogItem(FogTris, WhiteRes);
                FogItem.BlendMode = SE_BLEND_Translucent;
                Canvas->DrawItem(FogItem);
            }
        }
    }

    // 4. Shaded Territory Sector Fills & Crisp Dashed Inner Borders (clipped to minimap circle, matching ref1/ref2)
    for (const FWW3CohSectorPoly& Sec : Sectors)
    {
        if (Sec.WorldVerts.Num() < 3) continue;
        TArray<FVector2D> Poly;
        Poly.Reserve(Sec.WorldVerts.Num() + 8);
        for (const FVector& WV : Sec.WorldVerts)
        {
            const float InvExt = 1.f / FMath::Max(1.f, WorldExtentUU);
            const float NX = WV.Y * InvExt * 2.f;
            const float NY = -WV.X * InvExt * 2.f;
            const float RX = NX * CosT - NY * SinT;
            const float RY = NX * SinT + NY * CosT;
            Poly.Add(C + FVector2D(RX, RY) * R);
        }
        if (SignedPolyArea(Poly) < 0.f)
        {
            Algo::Reverse(Poly);
        }
        ClipPolyToCircle(Poly, C, R - 1.f, 24);
        if (Poly.Num() < 3) continue;

        FLinearColor FillCol(0.62f, 0.56f, 0.42f, 0.13f);   // Neutral dusty sand tint
        FLinearColor BorderCol(0.78f, 0.74f, 0.64f, 0.64f); // Neutral dashed outline
        if (Sec.bRazed)
        {
            FillCol   = FLinearColor(0.32f, 0.33f, 0.35f, 0.18f);
            BorderCol = FLinearColor(0.50f, 0.50f, 0.52f, 0.62f);
        }
        else if (Sec.OwnerTeam == PlayerTeam)
        {
            FillCol   = FLinearColor(0.18f, 0.44f, 0.78f, 0.27f); // CoH Friendly sector fill
            BorderCol = FLinearColor(0.32f, 0.64f, 0.98f, 0.94f);
        }
        else if (Sec.OwnerTeam >= 0)
        {
            FillCol   = FLinearColor(0.78f, 0.20f, 0.16f, 0.27f); // CoH Hostile sector fill
            BorderCol = FLinearColor(0.94f, 0.28f, 0.22f, 0.94f);
        }

        FVector2D Centroid = FVector2D::ZeroVector;
        for (const FVector2D& Pt : Poly) Centroid += Pt;
        Centroid /= static_cast<float>(Poly.Num());

        if (WhiteRes)
        {
            TArray<FCanvasUVTri> Tris;
            Tris.Reserve(Poly.Num());
            for (int32 i = 0; i < Poly.Num(); ++i)
            {
                FCanvasUVTri& Tri = Tris.AddDefaulted_GetRef();
                Tri.V0_Pos = Centroid;
                Tri.V1_Pos = Poly[i];
                Tri.V2_Pos = Poly[(i + 1) % Poly.Num()];
                Tri.V0_UV = Tri.V1_UV = Tri.V2_UV = FVector2D::ZeroVector;
                Tri.V0_Color = Tri.V1_Color = Tri.V2_Color = FillCol;
            }
            FCanvasTriangleItem SecItem(Tris, WhiteRes);
            SecItem.BlendMode = SE_BLEND_Translucent;
            Canvas->DrawItem(SecItem);
        }

        // Crisp dashed inner borders slightly inset toward sector centroid so blue-vs-red frontlines pop cleanly
        const float InnerInsetPx = 1.3f;
        const FLinearColor DarkDashRim(0.02f, 0.024f, 0.03f, Sec.OwnerTeam >= 0 ? 0.68f : 0.42f);
        const bool bContested = (Sec.CapturingTeam >= 0 && Sec.CaptureProgress > 0.01f && Sec.CaptureProgress < 0.99f);
        const float DashLen = bContested ? 3.5f : 4.5f;
        const float GapLen = bContested ? 2.5f : 2.8f;
        const float LineThick = (Sec.OwnerTeam >= 0 || Sec.bVictoryPoint) ? 1.45f : 1.05f;
        for (int32 i = 0; i < Poly.Num(); ++i)
        {
            FVector2D A = Poly[i];
            FVector2D B = Poly[(i + 1) % Poly.Num()];
            const FVector2D ToCA = (Centroid - A).GetSafeNormal();
            const FVector2D ToCB = (Centroid - B).GetSafeNormal();
            A += ToCA * InnerInsetPx;
            B += ToCB * InnerInsetPx;
            DrawDashedLine(Canvas, A, B, DarkDashRim, LineThick + 1.0f, DashLen, GapLen);
            DrawDashedLine(Canvas, A, B, BorderCol, LineThick, DashLen, GapLen);
        }
    }

    // 5. Sector / VP Star Icons centered in each sector (when inside circle)
    for (const FWW3CohSectorPoly& Sec : Sectors)
    {
        if (!Sec.bVictoryPoint) continue;
        const FVector2D P = WorldToCircularMinimap(Layout, WorldExtentUU, Sec.CenterWorld);
        if (!PointInCircle(P, C, R - 5.f)) continue;
        const float IconSz = FMath::Clamp(11.f * Layout.Scale, 8.f, 20.f);
        const FLinearColor SC = Sec.bRazed
            ? FLinearColor(0.55f, 0.55f, 0.58f, 1.f)
            : (Sec.OwnerTeam == PlayerTeam ? FLinearColor(0.32f, 0.72f, 1.f, 1.f)
                : (Sec.OwnerTeam >= 0 ? FLinearColor(0.98f, 0.30f, 0.24f, 1.f) : FLinearColor(0.94f, 0.86f, 0.44f, 1.f)));
        if (IsTextureReadyForCanvas(Tex.StarVP))
        {
            DrawTex(Canvas, Tex.StarVP, P.X - IconSz * 0.5f, P.Y - IconSz * 0.5f, IconSz, IconSz, SC);
        }
        else
        {
            const float Dr = IconSz * 0.42f;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X, P.Y - Dr, P.X + Dr, P.Y, SC, 1.6f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X + Dr, P.Y, P.X, P.Y + Dr, SC, 1.6f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X, P.Y + Dr, P.X - Dr, P.Y, SC, 1.6f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X - Dr, P.Y, P.X, P.Y - Dr, SC, 1.6f);
        }
    }
    (void)SelectedTownId;

    // 6. Ground/building/hero unit blips + airborne aircraft/missiles (clipped to circle)
    const float ThreatPulse = 0.5f + 0.5f * FMath::Sin(TimeSec * 9.5f);
    for (const FWW3MinimapBlip& B : Blips)
    {
        const FVector2D P = WorldToCircularMinimap(Layout, WorldExtentUU, B.WorldLoc);
        if (!PointInCircle(P, C, R - 3.f)) continue;

        const bool bIsAir = (B.BlipKind == EWW3MinimapBlipKind::AirFriendly || B.BlipKind == EWW3MinimapBlipKind::AirHostile);
        const bool bIsMissile = (B.BlipKind == EWW3MinimapBlipKind::MissileFriendly || B.BlipKind == EWW3MinimapBlipKind::MissileHostile);
        if (bIsAir)
        {
            const bool bHostile = (B.BlipKind == EWW3MinimapBlipKind::AirHostile);
            const FLinearColor AirCol = bHostile
                ? FLinearColor(1.f, FMath::Lerp(0.24f, 0.68f, ThreatPulse), 0.16f, 1.f)
                : FLinearColor(0.88f, 0.94f, 1.f, 0.98f);
            const float HeadingRad = FMath::DegreesToRadians(B.HeadingYawDeg + Layout.MinimapTiltDeg);
            const FVector2D Fwd(FMath::Sin(HeadingRad), -FMath::Cos(HeadingRad));
            const FVector2D Rgt(FMath::Cos(HeadingRad), FMath::Sin(HeadingRad));
            const FVector2D Nose = P + Fwd * 4.0f;
            const FVector2D WL = P - Fwd * 2.6f - Rgt * 3.0f;
            const FVector2D WR = P - Fwd * 2.6f + Rgt * 3.0f;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, WL.X, WL.Y, Nose.X, Nose.Y, AirCol, 1.5f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, Nose.X, Nose.Y, WR.X, WR.Y, AirCol, 1.5f);
        }
        else if (bIsMissile)
        {
            const bool bHostile = (B.BlipKind == EWW3MinimapBlipKind::MissileHostile);
            const FLinearColor MslCol = bHostile
                ? FLinearColor(1.f, FMath::Lerp(0.18f, 0.65f, ThreatPulse), 0.14f, 1.f)
                : FLinearColor(0.95f, 0.88f, 0.42f, 1.f);
            const float DR = bHostile ? (3.4f + ThreatPulse * 1.3f) : 2.8f;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X, P.Y - DR, P.X + DR, P.Y, MslCol, 1.4f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X + DR, P.Y, P.X, P.Y + DR, MslCol, 1.4f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X, P.Y + DR, P.X - DR, P.Y, MslCol, 1.4f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X - DR, P.Y, P.X, P.Y - DR, MslCol, 1.4f);
        }
        else
        {
            // Compact uncluttered CoH minimap blips (~35% smaller than previous pass)
            const float Sz = B.bHero ? 3.8f : (B.bBuilding ? 3.4f : FMath::Max(1.8f, B.SizePx));
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - Sz * 0.5f - 0.5f, P.Y - Sz * 0.5f - 0.5f, Sz + 1.0f, Sz + 1.0f,
                FLinearColor(0.f, 0.f, 0.f, 0.86f));
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - Sz * 0.5f, P.Y - Sz * 0.5f, Sz, Sz, B.Color);
        }
    }

    // 7. Expanding tactical alert pings clipped to circle (tighter radius to avoid cluttering minimap center)
    for (const FWW3MinimapPing& Pg : Pings)
    {
        const FVector2D P = WorldToCircularMinimap(Layout, WorldExtentUU, Pg.WorldLoc);
        if (!PointInCircle(P, C, R - 2.f)) continue;
        const float PR = FMath::Lerp(3.f, 12.f * Layout.Scale, Pg.Phase01);
        const float Alpha = (1.f - Pg.Phase01) * 0.88f;
        const FLinearColor PC(Pg.Color.R, Pg.Color.G, Pg.Color.B, Alpha);
        constexpr int32 RingSegs = 20;
        for (int32 i = 0; i < RingSegs; ++i)
        {
            const float A0 = (2.f * PI * i) / RingSegs;
            const float A1 = (2.f * PI * (i + 1)) / RingSegs;
            FVector2D S0, S1;
            if (ClipSegmentToCircle(P + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * PR,
                                    P + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * PR, C, R - 1.f, S0, S1))
            {
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, S0.X, S0.Y, S1.X, S1.Y, PC, 1.35f);
            }
        }
    }

    // 8. White RTS camera frustum trapezoid (rotated by camera yaw + map tilt, clipped strictly inside circle!)
    {
        const FVector2D CamPt = WorldToCircularMinimap(Layout, WorldExtentUU, CameraFocusWorld);
        const float HalfH = FMath::Clamp((CameraArmLength * 0.44f / FMath::Max(1.f, WorldExtentUU)) * (R * 2.f), 8.f, R * 0.62f);
        const float FarHalfW = HalfH * 1.65f;
        const float NearHalfW = HalfH * 1.12f;
        const float YawRad = FMath::DegreesToRadians(CameraYawDeg + Layout.MinimapTiltDeg);
        const FVector2D Fwd(FMath::Sin(YawRad), -FMath::Cos(YawRad));
        const FVector2D Rgt(FMath::Cos(YawRad), FMath::Sin(YawRad));

        const FVector2D FarL  = CamPt + Fwd * HalfH - Rgt * FarHalfW;
        const FVector2D FarR  = CamPt + Fwd * HalfH + Rgt * FarHalfW;
        const FVector2D NearR = CamPt - Fwd * HalfH + Rgt * NearHalfW;
        const FVector2D NearL = CamPt - Fwd * HalfH - Rgt * NearHalfW;
        const FLinearColor CamCol(1.f, 1.f, 1.f, 0.94f);
        const FVector2D Quad[4] = { FarL, FarR, NearR, NearL };
        for (int32 i = 0; i < 4; ++i)
        {
            FVector2D S0, S1;
            if (ClipSegmentToCircle(Quad[i], Quad[(i + 1) % 4], C, R - 1.5f, S0, S1))
            {
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, S0.X, S0.Y, S1.X, S1.Y, CamCol, 1.6f);
            }
        }
    }

    // 9. Circular steel compass ring bezel overlaid on top of minimap edges
    const FVector4& BR = Layout.MinimapBezelRect;
    if (IsTextureReadyForCanvas(Tex.MinimapBezel))
    {
        DrawTex(Canvas, Tex.MinimapBezel, BR.X, BR.Y, BR.Z, BR.W, FLinearColor::White);
    }
    else
    {
        // Procedural concentric steel ring fallback with compass ticks
        constexpr int32 RingSegs = 48;
        const float MidR = R + (BR.Z * 0.5f - R) * 0.5f;
        for (int32 i = 0; i < RingSegs; ++i)
        {
            const float A0 = (2.f * PI * i) / RingSegs;
            const float A1 = (2.f * PI * (i + 1)) / RingSegs;
            const FVector2D P0 = C + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * MidR;
            const FVector2D P1 = C + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * MidR;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P0.X, P0.Y, P1.X, P1.Y, FLinearColor(0.14f, 0.15f, 0.17f, 0.96f), BR.Z * 0.085f);
            const FVector2D I0 = C + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * R;
            const FVector2D I1 = C + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * R;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, I0.X, I0.Y, I1.X, I1.Y, FLinearColor(0.42f, 0.44f, 0.48f, 0.95f), 2.f);
            if (i % 4 == 0)
            {
                const FVector2D T0 = C + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * (R + 2.f);
                const FVector2D T1 = C + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * (R + 9.f * Layout.Scale);
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, T0.X, T0.Y, T1.X, T1.Y,
                    (i % 12 == 0) ? FLinearColor(0.84f, 0.68f, 0.28f, 0.95f) : FLinearColor(0.54f, 0.56f, 0.60f, 0.8f), 1.5f);
            }
        }
    }

    // Tilted true-North indicator badge on the bezel rim
    const float NorthAng = -PI * 0.5f + TiltRad;
    const FVector2D NPos = C + FVector2D(FMath::Cos(NorthAng), FMath::Sin(NorthAng)) * (R + BR.Z * 0.055f);
    const float NScale = FMath::Clamp(0.56f * Layout.Scale, 0.42f, 0.98f);
    DrawFilledCircle(Canvas, NPos.X, NPos.Y, 7.5f * Layout.Scale, FLinearColor(0.08f, 0.09f, 0.11f, 0.94f), 16);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("N"), NPos.X, NPos.Y - 6.5f * Layout.Scale, FLinearColor(0.95f, 0.80f, 0.30f, 1.f), NScale, false, true);
}

bool FWW3CohHudDraw::DrawBezelRoundButton(UCanvas* Canvas, float CX, float CY, float Radius,
                                          const FVector2D& MousePos, const FString& Glyph,
                                          bool bActive, const FLinearColor& ActiveColor, float Scale)
{
    if (!Canvas || Radius <= 4.f) return false;
    (void)ActiveColor;
    const bool bHover = PointInCircle(MousePos, FVector2D(CX, CY), Radius);

    const FLinearColor OuterCol = bHover
        ? CohSRGB(0xC8, 0xAA, 0x64, 0.98f)
        : (bActive ? CohWeatheredBrassCol() : CohMachinedBevelHi());
    const FLinearColor InnerCol = bActive
        ? CohSRGB(0x30, 0x29, 0x1A, 0.96f)
        : (bHover ? CohBtnSlateEnabled() : CohDeepShadowCol());

    DrawFilledCircle(Canvas, CX, CY + 1.f, Radius + 1.2f, FLinearColor(0.f, 0.f, 0.f, 0.65f), 20);
    DrawFilledCircle(Canvas, CX, CY, Radius, OuterCol, 20);
    DrawFilledCircle(Canvas, CX, CY, FMath::Max(2.f, Radius - 1.8f), InnerCol, 20);

    const float GScale = FMath::Clamp(0.46f * Scale, 0.36f, 0.88f);
    const FLinearColor TxtCol = bActive ? FLinearColor(1.f, 0.96f, 0.82f, 1.f) : FLinearColor(0.88f, 0.90f, 0.92f, 0.96f);
    const FVector2D GlyphSz = FWW3TacticalHUDHelper::MeasureText(Canvas, Glyph, GScale, false);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Glyph, CX, CY - static_cast<float>(GlyphSz.Y) * 0.5f, TxtCol, GScale, false, true);
    return bHover;
}

void FWW3CohHudDraw::DrawOutlinedText(UCanvas* Canvas, const FString& Text, float X, float Y,
                                      const FLinearColor& Color, float Scale, bool bLarge, bool bCentered, float OutlinePx)
{
    if (!Canvas || Text.IsEmpty() || Color.A <= 0.01f) return;
    UFont* Font = GEngine ? (bLarge ? GEngine->GetLargeFont() : GEngine->GetMediumFont()) : nullptr;
    if (!Font && GEngine) Font = GEngine->GetSmallFont();
    if (!Font) return;

    const FText Txt = FText::FromString(Text);
    const float O = FMath::Clamp(OutlinePx, 1.f, 3.5f);
    const float Diag = O * 0.72f;
    const FLinearColor OutCol(0.01f, 0.01f, 0.015f, FMath::Clamp(Color.A * 0.98f, 0.f, 1.f));
    const FVector2D Offsets[8] = {
        FVector2D(-O, 0.f), FVector2D(O, 0.f), FVector2D(0.f, -O), FVector2D(0.f, O),
        FVector2D(-Diag, -Diag), FVector2D(Diag, -Diag), FVector2D(-Diag, Diag), FVector2D(Diag, Diag)
    };
    for (const FVector2D& D : Offsets)
    {
        FCanvasTextItem OutItem(FVector2D(X + D.X, Y + D.Y), Txt, Font, OutCol);
        OutItem.Scale = FVector2D(Scale, Scale);
        OutItem.bCentreX = bCentered;
        Canvas->DrawItem(OutItem);
    }

    FCanvasTextItem MainItem(FVector2D(X, Y), Txt, Font, Color);
    MainItem.Scale = FVector2D(Scale, Scale);
    MainItem.bCentreX = bCentered;
    Canvas->DrawItem(MainItem);
}

void FWW3CohHudDraw::DrawSuppressionAlertBadge(UCanvas* Canvas, float CenterX, float TopY,
                                               EWW3SuppressionState State, float Scale, bool bDrawLabel, float Alpha)
{
    if (!Canvas || State == EWW3SuppressionState::None || Alpha <= 0.02f) return;

    const bool bPinned = (State == EWW3SuppressionState::Pinned);
    const float S = FMath::Clamp(Scale, 0.72f, 1.8f);
    // Crisp CoH #FF3B30 crimson for Pinned!, warm amber-yellow for Suppressed
    const FLinearColor MainCol = bPinned
        ? CohSRGB(0xFF, 0x3B, 0x30, Alpha)
        : CohSRGB(0xFF, 0xBE, 0x26, Alpha);
    const FLinearColor DarkRim(0.01f, 0.01f, 0.015f, Alpha * 0.98f);
    const FLinearColor InnerFill = bPinned
        ? FLinearColor(0.76f, 0.08f, 0.06f, Alpha * 0.96f)
        : FLinearColor(0.74f, 0.48f, 0.04f, Alpha * 0.96f);

    float IconTopY = TopY;
    if (bDrawLabel)
    {
        const FString Label = bPinned ? TEXT("Pinned!") : TEXT("Suppressed");
        const float TxtScale = FMath::Clamp((bPinned ? 0.86f : 0.74f) * S, 0.62f, 1.45f);
        DrawOutlinedText(Canvas, Label, CenterX, TopY, MainCol, TxtScale, false, true, 2.0f);
        IconTopY = TopY + FMath::RoundToFloat(15.f * S);
    }

    // Crisp CoH red/amber downward-chevron exclamation shield directly beneath the text (matches ref3_suppression.png)
    const float SW = FMath::RoundToFloat(15.f * S);
    const float SH = FMath::RoundToFloat(16.f * S);
    const float X0 = CenterX - SW * 0.5f;
    const float BodyH = SH * 0.60f;

    // 2px solid black outer silhouette
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 - 2.f, IconTopY - 2.f, SW + 4.f, BodyH + 3.f, DarkRim);
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0, IconTopY, SW, BodyH, InnerFill);
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0, IconTopY, SW, 2.5f * S, MainCol);

    if (IsTextureReadyForCanvas(Canvas->DefaultTexture))
    {
        const FTextureResource* WhiteRes = Canvas->DefaultTexture->GetResource();
        // Black backing triangle tip
        FCanvasUVTri OutTri;
        OutTri.V0_Pos = FVector2D(X0 - 2.f, IconTopY + BodyH);
        OutTri.V1_Pos = FVector2D(X0 + SW + 2.f, IconTopY + BodyH);
        OutTri.V2_Pos = FVector2D(CenterX, IconTopY + SH + 2.f);
        OutTri.V0_UV = OutTri.V1_UV = OutTri.V2_UV = FVector2D::ZeroVector;
        OutTri.V0_Color = OutTri.V1_Color = OutTri.V2_Color = DarkRim;
        FCanvasTriangleItem OutTip(OutTri, WhiteRes);
        OutTip.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(OutTip);

        // Crimson/amber inner shield tip
        FCanvasUVTri TipTri;
        TipTri.V0_Pos = FVector2D(X0, IconTopY + BodyH);
        TipTri.V1_Pos = FVector2D(X0 + SW, IconTopY + BodyH);
        TipTri.V2_Pos = FVector2D(CenterX, IconTopY + SH);
        TipTri.V0_UV = TipTri.V1_UV = TipTri.V2_UV = FVector2D::ZeroVector;
        TipTri.V0_Color = TipTri.V1_Color = TipTri.V2_Color = InnerFill;
        FCanvasTriangleItem TipItem(TipTri, WhiteRes);
        TipItem.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(TipItem);
    }

    // Crisp outer crimson rim lines
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0, IconTopY, X0 + SW, IconTopY, MainCol, 1.4f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0, IconTopY, X0, IconTopY + BodyH, MainCol, 1.3f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0 + SW, IconTopY, X0 + SW, IconTopY + BodyH, MainCol, 1.3f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0, IconTopY + BodyH, CenterX, IconTopY + SH, MainCol, 1.5f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0 + SW, IconTopY + BodyH, CenterX, IconTopY + SH, MainCol, 1.5f);

    // High-contrast white exclamation + downward pressure chevron inside the shield
    const FLinearColor SymCol(1.f, 0.96f, 0.92f, Alpha);
    const float ExTop = IconTopY + 2.5f * S;
    const float ExBot = IconTopY + BodyH * 0.92f;
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, CenterX, ExTop, CenterX, ExBot, SymCol, 2.0f * S);
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, CenterX - 1.1f * S, IconTopY + BodyH + 1.2f * S, 2.2f * S, 2.2f * S, SymCol);
    if (bPinned)
    {
        // Dual downward chevron ticks flanking the exclamation for unmistakable pinned state
        const float CW = SW * 0.36f;
        const float CY = IconTopY + BodyH * 0.66f;
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, CenterX - CW, CY - 2.f * S, CenterX - CW * 0.45f, CY + 1.5f * S, SymCol, 1.3f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, CenterX + CW, CY - 2.f * S, CenterX + CW * 0.45f, CY + 1.5f * S, SymCol, 1.3f);
    }
}

void FWW3CohHudDraw::DrawNatoRoleSymbol(UCanvas* Canvas, float CX, float CY, float HalfW, float HalfH,
                                        const FString& RoleGlyph, bool bHero, bool bBuilding)
{
    if (!Canvas || HalfW <= 1.5f || HalfH <= 1.5f) return;

    const FLinearColor ShadowCol(0.02f, 0.024f, 0.030f, 0.86f);
    const FLinearColor WhiteSym(0.98f, 0.98f, 0.99f, 0.99f);
    const FLinearColor GoldSym(1.00f, 0.88f, 0.28f, 1.00f);

    const TCHAR Code = RoleGlyph.IsEmpty() ? TEXT('I') : FChar::ToUpper(RoleGlyph[0]);

    auto StrokeLine = [&](float X0, float Y0, float X1, float Y1, const FLinearColor& Col, float Thick)
    {
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0, Y0 + 0.7f, X1, Y1 + 0.7f, ShadowCol, Thick + 1.2f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0, Y0, X1, Y1, Col, Thick);
    };

    if (bHero || Code == TEXT('H'))
    {
        // Crisp 5-point gold star with dark backing medallion so it pops on the hero shield
        const float ROuter = FMath::Min(HalfW, HalfH) * 1.05f;
        const float RInner = ROuter * 0.44f;
        DrawFilledCircle(Canvas, CX, CY, ROuter + 1.1f, FLinearColor(0.05f, 0.04f, 0.02f, 0.90f), 14);
        FVector2D Pts[10];
        for (int32 i = 0; i < 10; ++i)
        {
            const float Ang = -PI * 0.5f + (PI * static_cast<float>(i)) / 5.f;
            const float Rad = (i % 2 == 0) ? ROuter : RInner;
            Pts[i] = FVector2D(CX + FMath::Cos(Ang) * Rad, CY + FMath::Sin(Ang) * Rad);
        }
        if (IsTextureReadyForCanvas(Canvas->DefaultTexture))
        {
            const FTextureResource* WhiteRes = Canvas->DefaultTexture->GetResource();
            TArray<FCanvasUVTri> Tris;
            Tris.Reserve(10);
            for (int32 i = 0; i < 10; ++i)
            {
                FCanvasUVTri& T = Tris.AddDefaulted_GetRef();
                T.V0_Pos = FVector2D(CX, CY);
                T.V1_Pos = Pts[i];
                T.V2_Pos = Pts[(i + 1) % 10];
                T.V0_UV = T.V1_UV = T.V2_UV = FVector2D::ZeroVector;
                T.V0_Color = T.V1_Color = T.V2_Color = GoldSym;
            }
            FCanvasTriangleItem StarItem(Tris, WhiteRes);
            StarItem.BlendMode = SE_BLEND_Translucent;
            Canvas->DrawItem(StarItem);
        }
        else
        {
            for (int32 i = 0; i < 10; ++i)
            {
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, Pts[i].X, Pts[i].Y, Pts[(i + 1) % 10].X, Pts[(i + 1) % 10].Y, GoldSym, 1.4f);
            }
        }
        return;
    }

    if (bBuilding || Code == TEXT('B'))
    {
        // Crisp white chevron roof + solid base (HQ / Building emblem)
        const float RW = HalfW * 0.92f;
        const float RH = HalfH * 0.82f;
        StrokeLine(CX - RW, CY, CX, CY - RH, WhiteSym, 1.8f);
        StrokeLine(CX, CY - RH, CX + RW, CY, WhiteSym, 1.8f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, CX - RW * 0.66f - 0.6f, CY - 0.2f, RW * 1.32f + 1.2f, RH * 0.92f + 1.2f, ShadowCol);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, CX - RW * 0.66f, CY + 0.3f, RW * 1.32f, RH * 0.85f, WhiteSym);
        return;
    }

    if (Code == TEXT('A'))
    {
        // NATO Armor symbol: crisp white horizontal oval / racetrack
        const float RX = HalfW * 0.95f;
        const float RY = HalfH * 0.68f;
        constexpr int32 Segs = 14;
        FVector2D Prev = FVector2D::ZeroVector;
        for (int32 i = 0; i <= Segs; ++i)
        {
            const float A = (2.f * PI * static_cast<float>(i)) / static_cast<float>(Segs);
            const FVector2D Cur(CX + FMath::Cos(A) * RX, CY + FMath::Sin(A) * RY);
            if (i > 0)
            {
                StrokeLine(Prev.X, Prev.Y, Cur.X, Cur.Y, WhiteSym, 1.6f);
            }
            Prev = Cur;
        }
        return;
    }

    if (Code == TEXT('L'))
    {
        // NATO Recon / Light vehicle: crisp white diagonal slash + small center diamond
        const float SW = HalfW * 0.90f;
        const float SH = HalfH * 0.82f;
        StrokeLine(CX - SW, CY + SH, CX + SW, CY - SH, WhiteSym, 1.7f);
        const float DR = FMath::Min(HalfW, HalfH) * 0.44f;
        StrokeLine(CX, CY - DR, CX + DR, CY, WhiteSym, 1.3f);
        StrokeLine(CX + DR, CY, CX, CY + DR, WhiteSym, 1.3f);
        StrokeLine(CX, CY + DR, CX - DR, CY, WhiteSym, 1.3f);
        StrokeLine(CX - DR, CY, CX, CY - DR, WhiteSym, 1.3f);
        return;
    }

    if (Code == TEXT('R'))
    {
        // NATO Artillery / Mortar: crisp white solid circle dot
        const float DotR = FMath::Min(HalfW, HalfH) * 0.62f;
        DrawFilledCircle(Canvas, CX, CY + 0.6f, DotR + 1.0f, ShadowCol, 14);
        DrawFilledCircle(Canvas, CX, CY, DotR, WhiteSym, 14);
        return;
    }

    if (Code == TEXT('F'))
    {
        // NATO Aviation / Aircraft: crisp swept-wing chevron
        const float SW = HalfW * 0.92f;
        const float SH = HalfH * 0.78f;
        StrokeLine(CX - SW, CY + SH * 0.55f, CX, CY - SH, WhiteSym, 1.7f);
        StrokeLine(CX, CY - SH, CX + SW, CY + SH * 0.55f, WhiteSym, 1.7f);
        StrokeLine(CX - SW * 0.45f, CY + SH * 0.15f, CX + SW * 0.45f, CY + SH * 0.15f, WhiteSym, 1.4f);
        return;
    }

    if (Code == TEXT('N'))
    {
        // Naval: horizontal hull bar + vertical mast
        const float SW = HalfW * 0.90f;
        const float SH = HalfH * 0.78f;
        StrokeLine(CX - SW, CY + SH * 0.35f, CX + SW, CY + SH * 0.35f, WhiteSym, 1.8f);
        StrokeLine(CX, CY - SH, CX, CY + SH * 0.35f, WhiteSym, 1.6f);
        StrokeLine(CX - SW * 0.55f, CY - SH * 0.35f, CX + SW * 0.55f, CY - SH * 0.35f, WhiteSym, 1.3f);
        return;
    }

    // Default ('I' Infantry): bold crisp white NATO crossed-rifles X
    const float XW = HalfW * 0.88f;
    const float XH = HalfH * 0.82f;
    StrokeLine(CX - XW, CY - XH, CX + XW, CY + XH, WhiteSym, 1.85f);
    StrokeLine(CX + XW, CY - XH, CX - XW, CY + XH, WhiteSym, 1.85f);
}

void FWW3CohHudDraw::DrawCoHSquadBadge(UCanvas* Canvas, float AnchorX, float AnchorY,
                                       bool bFriendly, bool bHero, bool bBuilding,
                                       const FString& RoleGlyph, int32 VetRank,
                                       float HealthRatio01, int32 HealthPips,
                                       float MoraleRatio01, bool bSuppressed, bool bPinned,
                                       bool bSelected, const FLinearColor& CustomColor)
{
    if (!Canvas) return;

    // Constant screen-size CoH-style squad shield badge + thin health pips immediately right/above
    const float ShieldW = bHero ? 19.f : (bBuilding ? 17.f : 16.f);
    const float ShieldH = bHero ? 21.f : (bBuilding ? 18.f : 18.f);
    const float PipBarW = bBuilding ? 44.f : 32.f;
    const float PipBarH = 4.f;
    const float TotalW = ShieldW + 2.f + PipBarW;
    const float X0 = AnchorX - TotalW * 0.5f;
    const float Y0 = AnchorY - ShieldH;

    const FLinearColor TeamFill = (CustomColor.A > 0.01f)
        ? CustomColor
        : (bFriendly ? (bHero ? FLinearColor(0.88f, 0.68f, 0.16f, 0.96f) : FLinearColor(0.18f, 0.52f, 0.88f, 0.96f))
                     : FLinearColor(0.84f, 0.22f, 0.18f, 0.96f));
    const FLinearColor RimCol = bSelected
        ? FLinearColor(0.98f, 0.88f, 0.34f, 1.f)
        : (bPinned ? FLinearColor(1.f, 0.20f, 0.16f, 1.f) : FLinearColor(0.06f, 0.07f, 0.09f, 0.96f));

    // Shield polygon (top rect + pointed chevron tip)
    const float BodyH = ShieldH * 0.68f;
    const float SCX = X0 + ShieldW * 0.5f;
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 - 1.f, Y0 - 1.f, ShieldW + 2.f, BodyH + 1.5f, RimCol);
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0, Y0, ShieldW, BodyH, TeamFill);
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0, Y0, ShieldW, 2.f, FLinearColor(1.f, 1.f, 1.f, 0.26f));
    if (IsTextureReadyForCanvas(Canvas->DefaultTexture))
    {
        FCanvasUVTri Tri;
        Tri.V0_Pos = FVector2D(X0, Y0 + BodyH);
        Tri.V1_Pos = FVector2D(X0 + ShieldW, Y0 + BodyH);
        Tri.V2_Pos = FVector2D(SCX, Y0 + ShieldH);
        Tri.V0_UV = Tri.V1_UV = Tri.V2_UV = FVector2D::ZeroVector;
        Tri.V0_Color = Tri.V1_Color = Tri.V2_Color = TeamFill;
        FCanvasTriangleItem TipItem(Tri, Canvas->DefaultTexture->GetResource());
        TipItem.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(TipItem);
    }
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0, Y0 + BodyH, SCX, Y0 + ShieldH, RimCol, 1.2f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0 + ShieldW, Y0 + BodyH, SCX, Y0 + ShieldH, RimCol, 1.2f);

    // Bold geometric NATO military symbol inside shield (replaces microscopic single-letter glyph)
    DrawNatoRoleSymbol(Canvas, SCX, Y0 + BodyH * 0.56f, ShieldW * 0.34f, BodyH * 0.38f, RoleGlyph, bHero, bBuilding);

    // Small gold rank chevrons stacked right above the shield
    if (VetRank > 0)
    {
        const int32 VR = FMath::Clamp(VetRank, 1, 3);
        const FLinearColor Gold(0.98f, 0.84f, 0.28f, 1.f);
        for (int32 r = 0; r < VR; ++r)
        {
            const float CY = Y0 - 3.f - r * 3.5f;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, SCX - 4.f, CY, SCX, CY - 2.5f, FLinearColor(0.f, 0.f, 0.f, 0.9f), 2.5f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, SCX, CY - 2.5f, SCX + 4.f, CY, FLinearColor(0.f, 0.f, 0.f, 0.9f), 2.5f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, SCX - 3.5f, CY, SCX, CY - 2.2f, Gold, 1.4f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, SCX, CY - 2.2f, SCX + 3.5f, CY, Gold, 1.4f);
        }
    }

    // Thin segmented health pips immediately right of shield
    const float PX = X0 + ShieldW + 2.f;
    const float PY = Y0 + 3.f;
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, PX - 1.f, PY - 1.f, PipBarW + 2.f, PipBarH + 4.5f, FLinearColor(0.02f, 0.024f, 0.03f, 0.90f));
    const FLinearColor HpCol = bFriendly
        ? (HealthRatio01 > 0.55f ? FLinearColor(0.24f, 0.88f, 0.42f, 0.98f)
            : (HealthRatio01 > 0.28f ? FLinearColor(0.96f, 0.78f, 0.18f, 0.98f) : FLinearColor(0.96f, 0.22f, 0.16f, 0.98f)))
        : FLinearColor(0.94f, 0.26f, 0.20f, 0.98f);

    if (HealthPips > 1)
    {
        const float Gap = 1.f;
        const float SegW = (PipBarW - Gap * (HealthPips - 1)) / static_cast<float>(HealthPips);
        const float Filled = HealthRatio01 * static_cast<float>(HealthPips);
        for (int32 p = 0; p < HealthPips; ++p)
        {
            const float SX = PX + p * (SegW + Gap);
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, SX, PY, SegW, PipBarH, FLinearColor(0.10f, 0.12f, 0.14f, 0.92f));
            const float FillFrac = FMath::Clamp(Filled - static_cast<float>(p), 0.f, 1.f);
            if (FillFrac > 0.02f)
            {
                FWW3TacticalHUDHelper::DrawRectFill(Canvas, SX, PY, SegW * FillFrac, PipBarH, HpCol);
            }
        }
    }
    else
    {
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, PX, PY, PipBarW, PipBarH, FLinearColor(0.10f, 0.12f, 0.14f, 0.92f));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, PX, PY, PipBarW * FMath::Clamp(HealthRatio01, 0.f, 1.f), PipBarH, HpCol);
    }

    // Thin morale/suppression micro-line below health pips
    const FLinearColor MorCol = bPinned
        ? FLinearColor(0.98f, 0.18f, 0.14f, 0.98f)
        : (bSuppressed ? FLinearColor(0.98f, 0.72f, 0.16f, 0.98f) : FLinearColor(0.46f, 0.68f, 0.90f, 0.85f));
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, PX, PY + PipBarH + 1.f, PipBarW * FMath::Clamp(MoraleRatio01, 0.f, 1.f), 1.8f, MorCol);
}

bool FWW3CohHudDraw::DrawEventNotificationRow(UCanvas* Canvas, float X, float Y, float W, float H,
                                              const FWW3CohHudTexSet& Tex,
                                              const FString& Headline, const FLinearColor& Accent,
                                              float Alpha01, const FVector2D& MousePos, float Scale)
{
    if (!Canvas || Alpha01 <= 0.02f || W <= 30.f || H <= 14.f) return false;
    const bool bHover = (MousePos.X >= X && MousePos.X <= X + W && MousePos.Y >= Y && MousePos.Y <= Y + H);
    const float S = FMath::Clamp(Scale, 0.72f, 2.0f);

    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, W, H,
        CohSRGB(14, 17, 22, (bHover ? 0.94f : 0.84f) * Alpha01));
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y, X + W, Y, CohSRGB(64, 72, 82, 0.65f * Alpha01), 1.f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, X, Y + H, X + W, Y + H, CohSRGB(12, 14, 18, 0.85f * Alpha01), 1.f);
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, 3.0f, H, FLinearColor(Accent.R, Accent.G, Accent.B, Alpha01));

    const float IconDim = FMath::Clamp(H - 6.f * S, 14.f, 36.f);
    const float IconX = X + 5.5f * S;
    const float IconY = Y + (H - IconDim) * 0.5f;
    if (IsTextureReadyForCanvas(Tex.AlertIcon))
    {
        DrawTex(Canvas, Tex.AlertIcon, IconX, IconY, IconDim, IconDim, FLinearColor(1.f, 1.f, 1.f, Alpha01));
    }
    else
    {
        DrawFilledCircle(Canvas, IconX + IconDim * 0.5f, IconY + IconDim * 0.5f, IconDim * 0.46f,
            FLinearColor(0.98f, 0.80f, 0.18f, Alpha01), 16);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("!"), IconX + IconDim * 0.5f, IconY + 1.f,
            FLinearColor(0.06f, 0.04f, 0.02f, Alpha01), FMath::Clamp(0.74f * S, 0.56f, 1.2f), false, true);
    }

    const float TxtX = IconX + IconDim + 6.f * S;
    const float TxtMaxW = FMath::Max(20.f, (X + W - 6.f * S) - TxtX);
    const float FScale = FMath::Clamp(0.76f * S, 0.60f, 1.35f);
    const FString UpperHeadline = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Headline.ToUpper(), TxtMaxW, FScale);
    const FVector2D TxtSz = FWW3TacticalHUDHelper::MeasureText(Canvas, UpperHeadline, FScale);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, UpperHeadline,
        TxtX, Y + FMath::Max(1.f, (H - TxtSz.Y) * 0.46f),
        CohSRGB(0xFA, 0xF6, 0xE8, Alpha01), FScale);
    return bHover;
}
