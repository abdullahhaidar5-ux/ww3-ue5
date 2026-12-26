#pragma once

#include "CoreMinimal.h"
#include "WW3TheaterConfig.generated.h"

/**
 * Single authoritative lighting & bounded Histogram exposure preset (Wave 4 — P1-VIS-03).
 * Replaces conflicting C++ vs level lighting overrides and Manual EV100=0 night crush.
 */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3LightingPreset
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly) FName PresetId = TEXT("DayClear");
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SunIntensityLux = 8.2f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SunTempK = 5800.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SunPitchDeg = -40.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SunYawDeg = -52.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SkyLightIntensity = 1.05f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bSkyLightRealTimeCapture = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float FogDensity = 0.0042f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor FogInscattering = FLinearColor(0.62f, 0.56f, 0.46f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float MinEV100 = -0.6f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxEV100 = 1.4f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float ExposureBias = 0.0f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float BloomIntensity = 0.14f;

    static FORCEINLINE FWW3LightingPreset ForTimeAndWeather(const FName& ConditionKey, const FName& WeatherKey)
    {
        FWW3LightingPreset P;
        const FString C = ConditionKey.ToString().ToLower();
        const FString W = WeatherKey.ToString().ToLower();

        if (C.Contains(TEXT("night")))
        {
            P.PresetId = TEXT("NightOps");
            P.SunIntensityLux = 1.65f;
            P.SunTempK = 9200.f;
            P.SunPitchDeg = -32.f;
            P.SkyLightIntensity = 0.55f;
            P.FogDensity = 0.0068f;
            P.FogInscattering = FLinearColor(0.16f, 0.22f, 0.34f, 1.f);
            P.MinEV100 = -1.8f; // Bounded histogram lifts night visibility cleanly without washout!
            P.MaxEV100 = 0.4f;
            P.ExposureBias = 0.25f;
            P.BloomIntensity = 0.18f;
        }
        else if (C.Contains(TEXT("dusk")) || C.Contains(TEXT("dawn")))
        {
            P.PresetId = TEXT("GoldenDusk");
            P.SunIntensityLux = 4.8f;
            P.SunTempK = 3900.f;
            P.SunPitchDeg = -18.f;
            P.SkyLightIntensity = 0.85f;
            P.FogDensity = 0.0056f;
            P.FogInscattering = FLinearColor(0.72f, 0.48f, 0.32f, 1.f);
            P.MinEV100 = -1.0f;
            P.MaxEV100 = 1.1f;
            P.ExposureBias = 0.05f;
        }
        else if (W.Contains(TEXT("sand")) || W.Contains(TEXT("dust")))
        {
            P.PresetId = TEXT("DesertHaze");
            P.SunIntensityLux = 6.2f;
            P.SunTempK = 4800.f;
            P.FogDensity = 0.0095f;
            P.FogInscattering = FLinearColor(0.76f, 0.62f, 0.42f, 1.f);
        }
        else if (W.Contains(TEXT("rain")) || W.Contains(TEXT("storm")) || W.Contains(TEXT("fog")) || W.Contains(TEXT("overcast")))
        {
            P.PresetId = TEXT("OvercastStorm");
            P.SunIntensityLux = 4.6f;
            P.SunTempK = 6800.f;
            P.SkyLightIntensity = 0.90f;
            P.FogDensity = 0.0075f;
            P.FogInscattering = FLinearColor(0.46f, 0.50f, 0.56f, 1.f);
        }
        return P;
    }
};

/**
 * Multi-theater real DEM/OSM terrain & minimap resolution profile (Wave 4 — P0-VIS-01).
 * Routes coastal, temperate/European, and mountain/desert theaters to distinct sculpted terrain meshes
 * so landlocked maps NEVER inherit the Straits of Thunder sea trench!
 */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3TheaterTerrainProfile
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly) FName TheaterArchetype = TEXT("StraitsOfThunder");
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FString TerrainMeshAssetPath;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FString MinimapTexturePath;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bHasSeaChannel = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float WaterSurfaceZ = -120.f;

    static FORCEINLINE FWW3TheaterTerrainProfile ResolveForMap(FName MapId, FName Theme, bool bHasWater)
    {
        FWW3TheaterTerrainProfile Out;
        const FString IdL = MapId.ToString().ToLower();
        const FString ThL = Theme.ToString().ToLower();

        if (!bHasWater && (ThL.Contains(TEXT("mount")) || ThL.Contains(TEXT("snow")) || IdL.Contains(TEXT("salang")) || IdL.Contains(TEXT("zagros")) || IdL.Contains(TEXT("golan")) || IdL.Contains(TEXT("beqaa"))))
        {
            Out.TheaterArchetype = TEXT("SalangPass");
            Out.TerrainMeshAssetPath = TEXT("/Game/Maps/Terrain/SM_WW3_Theater_SalangPass/SM_WW3_Theater_SalangPass/StaticMeshes/SM_WW3_Theater_SalangPass");
            Out.MinimapTexturePath = TEXT("/Game/UI/Minimap/T_Minimap_SalangPass");
            Out.bHasSeaChannel = false;
            Out.WaterSurfaceZ = -9000.f;
            return Out;
        }
        if (!bHasWater)
        {
            Out.TheaterArchetype = TEXT("FuldaGap");
            Out.TerrainMeshAssetPath = TEXT("/Game/Maps/Terrain/SM_WW3_Theater_FuldaGap/SM_WW3_Theater_FuldaGap/StaticMeshes/SM_WW3_Theater_FuldaGap");
            Out.MinimapTexturePath = TEXT("/Game/UI/Minimap/T_Minimap_FuldaGap");
            Out.bHasSeaChannel = false;
            Out.WaterSurfaceZ = -9000.f;
            return Out;
        }

        Out.TheaterArchetype = TEXT("StraitsOfThunder");
        Out.TerrainMeshAssetPath = TEXT("/Game/Maps/Terrain/SM_WW3_StraitsOfThunder_Terrain/StaticMeshes/SM_WW3_StraitsOfThunder_Terrain");
        Out.MinimapTexturePath = TEXT("/Game/UI/Minimap/T_Minimap_StraitsOfThunder");
        Out.bHasSeaChannel = true;
        Out.WaterSurfaceZ = -120.f;
        return Out;
    }
};
