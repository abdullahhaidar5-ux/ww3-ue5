#pragma once

#include "CoreMinimal.h"
#include "Misc/PackageName.h"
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
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SunIntensityLux = 9.6f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SunTempK = 5150.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SunPitchDeg = -29.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SunYawDeg = -46.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SkyLightIntensity = 1.45f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bSkyLightRealTimeCapture = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float FogDensity = 0.0072f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor FogInscattering = FLinearColor(0.74f, 0.65f, 0.52f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float MinEV100 = -0.4f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxEV100 = 1.5f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float ExposureBias = 0.05f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float BloomIntensity = 0.16f;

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
 * Multi-theater real DEM/OSM terrain & minimap resolution profile (Wave 4 — P0-VIS-01 + Cycle 1 12-Archetype DEM/OSM Upgrade).
 * Routes ALL 60+ world maps to 12 real-world DEM terrain archetypes and 7 unmistakable biomes,
 * with safe FPackageName::DoesPackageExist fallback to cooked StraitsOfThunder / FuldaGap / SalangPass terrains & minimaps.
 */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3TheaterTerrainProfile
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly) FName TheaterArchetype = TEXT("StraitsOfThunder");
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FName DemArchetype = TEXT("strait_channel");
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BiomeKey = TEXT("coastal_desert");
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FString TerrainMeshAssetPath;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FString PreferredTerrainMeshPath;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FString MinimapTexturePath;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FString PreferredMinimapTexturePath;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bHasSeaChannel = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float WaterSurfaceZ = -120.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor SunColor = FLinearColor(1.00f, 0.94f, 0.84f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float SunTempK = 5150.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor PrimaryBiomeTint = FLinearColor(1.06f, 0.96f, 0.84f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor SecondaryBiomeTint = FLinearColor(0.92f, 0.84f, 0.72f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor WaterShallowColor = FLinearColor(0.032f, 0.072f, 0.092f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor WaterDeepColor = FLinearColor(0.012f, 0.028f, 0.048f, 1.f);

    static FORCEINLINE FString ResolveExistingPackagePath(const FString& PrimaryPkg, const FString& AltNestedPkg, const FString& FallbackPkg)
    {
        if (!PrimaryPkg.IsEmpty() && FPackageName::IsValidLongPackageName(PrimaryPkg) && FPackageName::DoesPackageExist(PrimaryPkg))
        {
            return PrimaryPkg;
        }
        if (!AltNestedPkg.IsEmpty() && FPackageName::IsValidLongPackageName(AltNestedPkg) && FPackageName::DoesPackageExist(AltNestedPkg))
        {
            return AltNestedPkg;
        }
        return FallbackPkg;
    }

    static FORCEINLINE FString ResolveDemPascalName(const FString& IdL, const FName& DemArch, const FString& ThL, bool bHasWater)
    {
        // Cycle 4 Iconic Global Conflict Maps (explicit AWS Terrarium DEM mappings)
        if (IdL == TEXT("manhattan_bridges"))    return TEXT("DniproUrban");
        if (IdL == TEXT("arctic_convoy"))        return TEXT("AlpineMountain");
        if (IdL == TEXT("kaliningrad_pocket"))   return TEXT("SuwalkiGap");
        if (IdL == TEXT("bab_el_mandeb_strait")) return TEXT("HormuzStrait");
        if (IdL == TEXT("seoul_han_river"))      return TEXT("KoreanDMZ");
        if (IdL == TEXT("normandy_hedgerows"))   return TEXT("FuldaGap");

        // Cycle 5 Iconic Global Conflict Maps (explicit AWS Terrarium DEM mappings)
        if (IdL == TEXT("london_thames"))        return TEXT("DniproUrban");
        if (IdL == TEXT("tokyo_bay"))            return TEXT("TaiwanStrait");
        if (IdL == TEXT("donbas_industrial"))    return TEXT("DniproUrban");
        if (IdL == TEXT("red_sea_convoy"))       return TEXT("HormuzStrait");

        // Cycle 6 Iconic Global Conflict Maps (explicit AWS Terrarium DEM mappings)
        if (IdL == TEXT("paris_seine"))          return TEXT("DniproUrban");
        if (IdL == TEXT("istanbul_bosphorus"))   return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("cairo_nile"))           return TEXT("SuezCanal");
        if (IdL == TEXT("dubai_marina"))         return TEXT("HormuzStrait");
        if (IdL == TEXT("baltic_suwalki"))       return TEXT("SuwalkiGap");
        if (IdL == TEXT("hormuz_island"))        return TEXT("HormuzStrait");

        // Cycle 7 Iconic Global Conflict Maps (explicit AWS Terrarium DEM mappings)
        if (IdL == TEXT("sydney_harbor"))        return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("rome_tiber"))           return TEXT("DniproUrban");
        if (IdL == TEXT("okinawa_naha"))         return TEXT("TaiwanStrait");
        if (IdL == TEXT("golan_heights"))        return TEXT("SalangPass");
        if (IdL == TEXT("black_sea_crimea"))     return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("panama_gatun"))         return TEXT("PanamaLocks");

        // Cycle 8 Iconic Global Conflict Maps (explicit AWS Terrarium DEM mappings)
        if (IdL == TEXT("berlin_spree"))         return TEXT("DniproUrban");
        if (IdL == TEXT("washington_potomac"))   return TEXT("DniproUrban");
        if (IdL == TEXT("mumbai_harbor"))        return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("rio_guanabara"))        return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("kashmir_siachen"))      return TEXT("AlpineMountain");
        if (IdL == TEXT("singapore_malacca"))    return TEXT("TaiwanStrait");

        // Cycle 9 Iconic Global Conflict Maps (explicit AWS Terrarium DEM mappings)
        if (IdL == TEXT("new_york_harbor"))      return TEXT("DniproUrban");
        if (IdL == TEXT("athens_piraeus"))       return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("barcelona_port"))       return TEXT("DniproUrban");
        if (IdL == TEXT("yucatan_cancun"))       return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("bosphorus_black_sea"))  return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("taiwan_kaohsiung"))     return TEXT("TaiwanStrait");

        // Cycle 10 Iconic Global Conflict Maps (explicit AWS Terrarium DEM mappings)
        if (IdL == TEXT("beijing_ring"))         return TEXT("DniproUrban");
        if (IdL == TEXT("kuala_lumpur_twin"))    return TEXT("DniproUrban");
        if (IdL == TEXT("toronto_lakefront"))    return TEXT("DniproUrban");
        if (IdL == TEXT("rotterdam_europoort"))  return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("taiwan_penghu"))        return TEXT("TaiwanStrait");
        if (IdL == TEXT("sinai_suez_south"))     return TEXT("SuezCanal");

        // Cycle 11 Iconic Global Conflict Maps (explicit AWS Terrarium DEM mappings -> 144 total)
        if (IdL == TEXT("moscow_river"))         return TEXT("DniproUrban");
        if (IdL == TEXT("delhi_yamuna"))         return TEXT("DniproUrban");
        if (IdL == TEXT("kyoto_osaka_bay"))      return TEXT("TaiwanStrait");
        if (IdL == TEXT("marseille_med"))        return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("finland_karelia"))      return TEXT("AlpineMountain");
        if (IdL == TEXT("yemen_aden_port"))      return TEXT("HormuzStrait");

        // Exact 12 real AWS Terrarium DEM StaticMeshes at /Game/Maps/Terrain/SM_WW3_Terrain_<PascalName>:
        // HormuzStrait, FuldaGap, SalangPass, TaiwanStrait, DniproUrban, CrimeaIsthmus,
        // KoreanDMZ, SuezCanal, SuwalkiGap, PanamaLocks, GibraltarRock, AlpineMountain
        // + Wave 5 Real-World South Lebanon Terraced Highlands: ArabSalim
        if (IdL == TEXT("arab_salim") || DemArch == TEXT("arab_salim") || DemArch == TEXT("levant"))
            return TEXT("ArabSalim");
        if (IdL == TEXT("suwalki_gap") || IdL == TEXT("suwalki") || IdL.Contains(TEXT("baltic")) || IdL == TEXT("rhine") || IdL == TEXT("rhine_front") || IdL == TEXT("koblenz_rhine") || IdL == TEXT("lake_balaton"))
            return TEXT("SuwalkiGap");
        if (IdL == TEXT("suez") || IdL == TEXT("suez_canal") || IdL.Contains(TEXT("red_sea")) || IdL == TEXT("nile") || IdL == TEXT("euphrates") || IdL == TEXT("mesopotamia") || IdL == TEXT("hawizeh") || IdL == TEXT("hawizeh_marshes") || IdL == TEXT("southern_marshes"))
            return TEXT("SuezCanal");
        if (IdL == TEXT("dnipro") || IdL == TEXT("gaza") || IdL == TEXT("aleppo") || IdL == TEXT("downtown_metro") || DemArch == TEXT("urban_metro"))
            return TEXT("DniproUrban");
        if (IdL == TEXT("crimea") || IdL.Contains(TEXT("black_sea")) || IdL == TEXT("bosphorus") || IdL == TEXT("caspian") || IdL == TEXT("harbour") || IdL == TEXT("breakwater") || DemArch == TEXT("coastal_port"))
            return TEXT("CrimeaIsthmus");
        if (IdL == TEXT("gibraltar") || IdL == TEXT("alcatraz_rock"))
            return TEXT("GibraltarRock");
        if (IdL == TEXT("panama_canal") || IdL == TEXT("panama") || IdL == TEXT("yangtze") || IdL == TEXT("yangtze_gorges") || IdL == TEXT("indus") || IdL == TEXT("punjab") || IdL == TEXT("ferryquarter") || DemArch == TEXT("canal_river"))
            return TEXT("PanamaLocks");
        if (IdL == TEXT("donbas"))
            return FPackageName::DoesPackageExist(TEXT("/Game/Maps/Terrain/SM_WW3_Terrain_Donbas")) ? TEXT("Donbas") : TEXT("DniproUrban");
        if (IdL == TEXT("dmziron"))
            return FPackageName::DoesPackageExist(TEXT("/Game/Maps/Terrain/SM_WW3_Terrain_DMZIron")) ? TEXT("DMZIron") : TEXT("KoreanDMZ");
        if (IdL == TEXT("arctic"))
            return FPackageName::DoesPackageExist(TEXT("/Game/Maps/Terrain/SM_WW3_Terrain_Arctic")) ? TEXT("Arctic") : TEXT("AlpineMountain");
        if (IdL == TEXT("korean_dmz") || IdL == TEXT("dmz") || DemArch == TEXT("korean_ridge"))
            return TEXT("KoreanDMZ");
        if (IdL == TEXT("taiwan") || IdL == TEXT("taiwan_strait") || IdL == TEXT("south_china_sea") || IdL == TEXT("okinawa") || IdL == TEXT("coral") || IdL == TEXT("atoll") || IdL == TEXT("mariana_islands") || IdL == TEXT("marshall_islands") || IdL == TEXT("caribbean") || IdL == TEXT("islands") || IdL == TEXT("honshu") || DemArch == TEXT("island_archipelago"))
            return TEXT("TaiwanStrait");
        if (IdL.Contains(TEXT("alps")) || IdL == TEXT("kashmir") || IdL == TEXT("kashmir_lac") || IdL == TEXT("caucasus") || IdL == TEXT("taiga") || IdL == TEXT("siberian_taiga") || IdL == TEXT("ural") || IdL == TEXT("splitridge") || IdL == TEXT("murmansk") || IdL == TEXT("lofoten") || DemArch == TEXT("arctic_tundra") || DemArch == TEXT("nordic_fjord"))
            return TEXT("AlpineMountain");
        if (IdL.Contains(TEXT("salang")) || IdL.Contains(TEXT("afghan")) || IdL.Contains(TEXT("khyber")) || IdL.Contains(TEXT("hindu")) || DemArch == TEXT("alpine_pass") || DemArch == TEXT("arid_mountain") || DemArch == TEXT("desert_dunes"))
            return TEXT("SalangPass");
        if (IdL == TEXT("fulda_gap") || IdL == TEXT("fulda") || IdL == TEXT("donbas_steppe") || IdL == TEXT("fourmills") || IdL == TEXT("sixroads") || DemArch == TEXT("european_plains"))
            return TEXT("FuldaGap");
        if (IdL == TEXT("strait") || IdL.Contains(TEXT("hormuz")) || IdL == TEXT("babelmandeb") || IdL == TEXT("bushehr_port") || IdL == TEXT("bandar_abbas") || IdL == TEXT("emirates") || IdL == TEXT("gulfoil") || IdL == TEXT("tihama") || IdL == TEXT("yemen_tihama") || DemArch == TEXT("strait_channel"))
            return TEXT("HormuzStrait");

        if (!bHasWater && (ThL.Contains(TEXT("snow")) || ThL.Contains(TEXT("arctic")))) return TEXT("AlpineMountain");
        if (!bHasWater && (ThL.Contains(TEXT("urban")) || ThL.Contains(TEXT("city")))) return TEXT("DniproUrban");
        if (!bHasWater && (ThL.Contains(TEXT("desert")) || ThL.Contains(TEXT("arid")) || ThL.Contains(TEXT("mount")))) return TEXT("SalangPass");
        return bHasWater ? TEXT("HormuzStrait") : TEXT("FuldaGap");
    }

    static FORCEINLINE FWW3TheaterTerrainProfile ResolveForMap(FName MapId, FName Theme, bool bHasWater)
    {
        FWW3TheaterTerrainProfile Out;
        const FString IdL = MapId.ToString().ToLower();
        const FString ThL = Theme.ToString().ToLower();

        // 1. Classify ALL 60+ maps into 12 real-world DEM terrain archetypes + 7 biomes
        FName DemArch = TEXT("strait_channel");
        FName Biome = TEXT("coastal_desert");
        FName LegacyTheater = TEXT("StraitsOfThunder");
        bool bSeaChannel = bHasWater;

        // Specific real-world map overrides first
        // Cycle 4 Iconic Global Conflict Maps (all feature water / river / strait crossings with bHasSeaChannel = true)
        if (IdL == TEXT("manhattan_bridges"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("arctic_convoy"))
        {
            DemArch = TEXT("nordic_fjord");
            Biome = TEXT("arctic_tundra");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("kaliningrad_pocket"))
        {
            DemArch = TEXT("european_plains");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("bab_el_mandeb_strait"))
        {
            DemArch = TEXT("strait_channel");
            Biome = TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("seoul_han_river"))
        {
            DemArch = TEXT("korean_ridge");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("normandy_hedgerows"))
        {
            DemArch = TEXT("european_plains");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        // Cycle 5 Iconic Global Conflict Maps
        else if (IdL == TEXT("london_thames"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("tokyo_bay"))
        {
            DemArch = TEXT("island_archipelago");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("donbas_industrial"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("FuldaGap");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("red_sea_convoy"))
        {
            DemArch = TEXT("strait_channel");
            Biome = TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        // Cycle 6 Iconic Global Conflict Maps
        else if (IdL == TEXT("paris_seine"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("istanbul_bosphorus"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("cairo_nile"))
        {
            DemArch = TEXT("canal_river");
            Biome = TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("dubai_marina"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("baltic_suwalki"))
        {
            DemArch = TEXT("european_plains");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("FuldaGap");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("hormuz_island"))
        {
            DemArch = TEXT("strait_channel");
            Biome = TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        // Cycle 7 Iconic Global Conflict Maps
        else if (IdL == TEXT("sydney_harbor"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("rome_tiber"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("okinawa_naha"))
        {
            DemArch = TEXT("island_archipelago");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("golan_heights"))
        {
            DemArch = TEXT("arid_mountain");
            Biome = TEXT("arid_mountain");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("black_sea_crimea"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("panama_gatun"))
        {
            DemArch = TEXT("canal_river");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        // Cycle 8 Iconic Global Conflict Maps
        else if (IdL == TEXT("berlin_spree"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("washington_potomac"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("mumbai_harbor"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("rio_guanabara"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("kashmir_siachen"))
        {
            DemArch = TEXT("alpine_pass");
            Biome = TEXT("alpine_snow");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("singapore_malacca"))
        {
            DemArch = TEXT("strait_channel");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        // Cycle 9 Iconic Global Conflict Maps
        else if (IdL == TEXT("new_york_harbor"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("athens_piraeus"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("barcelona_port"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("yucatan_cancun"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("bosphorus_black_sea"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("taiwan_kaohsiung"))
        {
            DemArch = TEXT("island_archipelago");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        // Cycle 10 Iconic Global Conflict Maps
        else if (IdL == TEXT("beijing_ring"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = bHasWater ? TEXT("StraitsOfThunder") : TEXT("FuldaGap");
            bSeaChannel = bHasWater;
        }
        else if (IdL == TEXT("kuala_lumpur_twin"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("toronto_lakefront"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("rotterdam_europoort"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("taiwan_penghu"))
        {
            DemArch = TEXT("island_archipelago");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("sinai_suez_south"))
        {
            DemArch = TEXT("canal_river");
            Biome = TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        // Cycle 11 Iconic Global Conflict Maps (144 total)
        else if (IdL == TEXT("moscow_river"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("alpine_snow");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("delhi_yamuna"))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("kyoto_osaka_bay"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("marseille_med"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("finland_karelia"))
        {
            DemArch = TEXT("arctic_tundra");
            Biome = TEXT("arctic_tundra");
            LegacyTheater = bHasWater ? TEXT("StraitsOfThunder") : TEXT("SalangPass");
            bSeaChannel = bHasWater;
        }
        else if (IdL == TEXT("yemen_aden_port"))
        {
            DemArch = TEXT("coastal_port");
            Biome = TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("arab_salim"))
        {
            DemArch = TEXT("arab_salim");
            Biome = TEXT("levant");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("dnipro"))
        {
            DemArch = TEXT("canal_river");
            Biome = TEXT("urban_metro");
            LegacyTheater = bHasWater ? TEXT("StraitsOfThunder") : TEXT("FuldaGap");
            bSeaChannel = bHasWater;
        }
        else if (IdL == TEXT("downtown_metro") || IdL == TEXT("gaza") || IdL == TEXT("aleppo") || ThL.Contains(TEXT("urban")) || ThL.Contains(TEXT("city")))
        {
            DemArch = TEXT("urban_metro");
            Biome = TEXT("urban_metro");
            LegacyTheater = TEXT("FuldaGap");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("donbas"))
        {
            DemArch = TEXT("canal_river");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("suwalki_gap") || IdL == TEXT("fulda_gap") || IdL == TEXT("fulda") || IdL == TEXT("donbas_steppe") || IdL == TEXT("fourmills") || IdL == TEXT("sixroads"))
        {
            DemArch = TEXT("european_plains");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("FuldaGap");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("dmziron"))
        {
            DemArch = TEXT("korean_ridge");
            Biome = ThL.Contains(TEXT("snow")) ? TEXT("alpine_snow") : TEXT("temperate_europe");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("korean_dmz") || IdL == TEXT("dmz"))
        {
            DemArch = TEXT("korean_ridge");
            Biome = ThL.Contains(TEXT("snow")) ? TEXT("alpine_snow") : TEXT("temperate_europe");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("murmansk") || IdL == TEXT("lofoten"))
        {
            DemArch = TEXT("nordic_fjord");
            Biome = TEXT("arctic_tundra");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("arctic"))
        {
            DemArch = TEXT("arctic_tundra");
            Biome = TEXT("arctic_tundra");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("taiga") || IdL == TEXT("siberian_taiga") || IdL == TEXT("ural") || IdL == TEXT("splitridge"))
        {
            DemArch = TEXT("arctic_tundra");
            Biome = TEXT("arctic_tundra");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("salang_pass") || IdL == TEXT("salang") || IdL == TEXT("khyber") || IdL == TEXT("khyber_pass") || IdL == TEXT("hindukush") || IdL == TEXT("hindu_kush") || IdL == TEXT("kashmir") || IdL == TEXT("kashmir_lac") || IdL == TEXT("caucasus"))
        {
            DemArch = TEXT("alpine_pass");
            Biome = (IdL.Contains(TEXT("salang")) || IdL.Contains(TEXT("kashmir")) || ThL.Contains(TEXT("snow"))) ? TEXT("alpine_snow") : TEXT("arid_mountain");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("zagros") || IdL == TEXT("golan") || IdL == TEXT("golanplateau") || IdL == TEXT("beqaa") || IdL == TEXT("south_lebanon") || IdL == TEXT("anatolia") || IdL == TEXT("hajar_mountains") || IdL == TEXT("yemen_highlands") || IdL == TEXT("najd"))
        {
            DemArch = TEXT("arid_mountain");
            Biome = TEXT("arid_mountain");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("oasis") || IdL == TEXT("rubalkhali") || IdL == TEXT("empty_quarter") || IdL == TEXT("sahara") || IdL == TEXT("siwa_oasis") || IdL == TEXT("kuwait") || IdL == TEXT("kuwait_burgan") || IdL == TEXT("persian_plateau") || IdL == TEXT("sinai_mesa") || IdL == TEXT("tarbasin"))
        {
            DemArch = TEXT("desert_dunes");
            Biome = TEXT("coastal_desert");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (IdL == TEXT("panama_canal") || IdL == TEXT("suez_canal") || IdL == TEXT("nile") || IdL == TEXT("euphrates") || IdL == TEXT("rhine") || IdL == TEXT("rhine_front") || IdL == TEXT("koblenz_rhine") || IdL == TEXT("yangtze") || IdL == TEXT("yangtze_gorges") || IdL == TEXT("indus") || IdL == TEXT("punjab") || IdL == TEXT("mesopotamia") || IdL == TEXT("ferryquarter") || IdL == TEXT("hawizeh") || IdL == TEXT("hawizeh_marshes") || IdL == TEXT("southern_marshes") || IdL == TEXT("lake_balaton"))
        {
            DemArch = TEXT("canal_river");
            if (IdL == TEXT("panama_canal")) Biome = TEXT("tropical_pacific");
            else if (IdL.Contains(TEXT("rhine")) || IdL.Contains(TEXT("balaton")) || IdL.Contains(TEXT("yangtze")) || IdL.Contains(TEXT("ferry"))) Biome = TEXT("temperate_europe");
            else Biome = TEXT("coastal_desert");
            LegacyTheater = bHasWater ? TEXT("StraitsOfThunder") : TEXT("FuldaGap");
            bSeaChannel = bHasWater;
        }
        else if (IdL == TEXT("south_china_sea") || IdL == TEXT("taiwan") || IdL == TEXT("taiwan_strait") || IdL == TEXT("okinawa") || IdL == TEXT("coral") || IdL == TEXT("atoll") || IdL == TEXT("mariana_islands") || IdL == TEXT("marshall_islands") || IdL == TEXT("caribbean") || IdL == TEXT("islands"))
        {
            DemArch = TEXT("island_archipelago");
            Biome = TEXT("tropical_pacific");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("alcatraz_rock") || IdL == TEXT("aegean") || IdL == TEXT("aegean_islands") || IdL == TEXT("dodecanese") || IdL == TEXT("farasan_islands") || IdL == TEXT("dahlak_islands"))
        {
            DemArch = TEXT("island_archipelago");
            Biome = (IdL == TEXT("alcatraz_rock")) ? TEXT("temperate_europe") : TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("strait") || IdL == TEXT("hormuz") || IdL == TEXT("hormuzgate") || IdL == TEXT("babelmandeb") || IdL == TEXT("bosphorus") || IdL == TEXT("gibraltar"))
        {
            DemArch = TEXT("strait_channel");
            Biome = (IdL == TEXT("bosphorus") || IdL == TEXT("gibraltar")) ? TEXT("temperate_europe") : TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (IdL == TEXT("bushehr_port") || IdL == TEXT("bandar_abbas") || IdL == TEXT("emirates") || IdL == TEXT("caspian") || IdL == TEXT("tihama") || IdL == TEXT("yemen_tihama") || IdL == TEXT("harbour") || IdL == TEXT("breakwater") || IdL == TEXT("gulfoil") || IdL == TEXT("honshu") || IdL == TEXT("black_sea_coast") || IdL == TEXT("crimea"))
        {
            DemArch = TEXT("coastal_port");
            Biome = (IdL == TEXT("honshu") || IdL == TEXT("black_sea_coast") || IdL == TEXT("crimea")) ? TEXT("temperate_europe") : TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }
        else if (!bHasWater && (ThL.Contains(TEXT("snow")) || ThL.Contains(TEXT("arctic"))))
        {
            DemArch = TEXT("arctic_tundra");
            Biome = TEXT("arctic_tundra");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (!bHasWater && (ThL.Contains(TEXT("mount")) || ThL.Contains(TEXT("alpine"))))
        {
            DemArch = TEXT("arid_mountain");
            Biome = TEXT("arid_mountain");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (!bHasWater && (ThL.Contains(TEXT("desert")) || ThL.Contains(TEXT("arid"))))
        {
            DemArch = TEXT("desert_dunes");
            Biome = TEXT("coastal_desert");
            LegacyTheater = TEXT("SalangPass");
            bSeaChannel = false;
        }
        else if (!bHasWater)
        {
            DemArch = TEXT("european_plains");
            Biome = TEXT("temperate_europe");
            LegacyTheater = TEXT("FuldaGap");
            bSeaChannel = false;
        }
        else
        {
            DemArch = TEXT("strait_channel");
            Biome = (ThL.Contains(TEXT("green")) || ThL.Contains(TEXT("temperate"))) ? TEXT("temperate_europe") : TEXT("coastal_desert");
            LegacyTheater = TEXT("StraitsOfThunder");
            bSeaChannel = true;
        }

        // 2. Determine fallback cooked terrain & minimap from LegacyTheater
        FString FallbackTerrain = TEXT("/Game/Maps/Terrain/SM_WW3_StraitsOfThunder_Terrain/StaticMeshes/SM_WW3_StraitsOfThunder_Terrain");
        FString FallbackMinimap = TEXT("/Game/UI/Minimap/T_Minimap_StraitsOfThunder");
        if (LegacyTheater == TEXT("SalangPass"))
        {
            FallbackTerrain = TEXT("/Game/Maps/Terrain/SM_WW3_Theater_SalangPass");
            FallbackMinimap = TEXT("/Game/UI/Minimap/T_Minimap_SalangPass");
        }
        else if (LegacyTheater == TEXT("FuldaGap"))
        {
            FallbackTerrain = TEXT("/Game/Maps/Terrain/SM_WW3_Theater_FuldaGap");
            FallbackMinimap = TEXT("/Game/UI/Minimap/T_Minimap_FuldaGap");
        }

        // 3. Resolve Cycle-1 12 Real AWS Terrarium DEM Terrains (/Game/Maps/Terrain/SM_WW3_Terrain_<PascalName>) & Per-Map Topographic Minimap
        const FString DemStr = DemArch.ToString();
        const FString DemPascal = ResolveDemPascalName(IdL, DemArch, ThL, bHasWater);
        const FString PreferredTerrain = FString::Printf(TEXT("/Game/Maps/Terrain/SM_WW3_Terrain_%s"), *DemPascal);
        const FString PreferredTerrainNested = FString::Printf(TEXT("/Game/Maps/Terrain/SM_WW3_Terrain_%s/StaticMeshes/SM_WW3_Terrain_%s"), *DemPascal, *DemPascal);

        const FString PerMapMinimap = (IdL == TEXT("arab_salim"))
            ? FString(TEXT("/Game/Maps/Terrain/T_WW3_Minimap_ArabSalim"))
            : (!IdL.IsEmpty() ? FString::Printf(TEXT("/Game/UI/Minimap/T_Minimap_%s"), *IdL) : FString());
        const FString PascalMinimap = (DemPascal == TEXT("ArabSalim"))
            ? FString(TEXT("/Game/Maps/Terrain/T_WW3_Minimap_ArabSalim"))
            : FString::Printf(TEXT("/Game/UI/Minimap/T_Minimap_%s"), *DemPascal);
        const FString ArchetypeMinimap = FString::Printf(TEXT("/Game/UI/Minimap/T_Minimap_%s"), *DemStr);
        const FString AltMinimap = (FPackageName::IsValidLongPackageName(PascalMinimap) && FPackageName::DoesPackageExist(PascalMinimap))
            ? PascalMinimap
            : ArchetypeMinimap;

        Out.TheaterArchetype = LegacyTheater;
        Out.DemArchetype = FName(*DemPascal);
        Out.BiomeKey = Biome;
        Out.PreferredTerrainMeshPath = PreferredTerrain;
        Out.TerrainMeshAssetPath = ResolveExistingPackagePath(PreferredTerrain, PreferredTerrainNested, FallbackTerrain);
        Out.PreferredMinimapTexturePath = !PerMapMinimap.IsEmpty() ? PerMapMinimap : AltMinimap;
        Out.MinimapTexturePath = ResolveExistingPackagePath(PerMapMinimap, AltMinimap, FallbackMinimap);
        Out.bHasSeaChannel = bSeaChannel;
        Out.WaterSurfaceZ = bSeaChannel ? -120.f : -9000.f;
        if (IdL == TEXT("arctic") || (bSeaChannel && Biome == TEXT("arctic_tundra")))
        {
            // Crisp icy arctic frost-blue river water tint
            Out.WaterShallowColor = FLinearColor(0.115f, 0.245f, 0.340f, 1.f);
            Out.WaterDeepColor = FLinearColor(0.028f, 0.085f, 0.155f, 1.f);
        }
        else if (IdL == TEXT("dnipro") || IdL == TEXT("donbas") || IdL == TEXT("dmziron"))
        {
            // Crisp steel-blue river water tint for Dnipro, Donbas & Korean DMZ Iron Triangle
            Out.WaterShallowColor = FLinearColor(0.038f, 0.115f, 0.165f, 1.f);
            Out.WaterDeepColor = FLinearColor(0.012f, 0.038f, 0.072f, 1.f);
        }
        if (IdL == TEXT("arab_salim") || Biome == TEXT("levant"))
        {
            // Warm Mediterranean/Levantine golden-hour sunlight & terraced olive/limestone palette
            Out.SunColor = FLinearColor(1.00f, 0.90f, 0.74f, 1.f);
            Out.SunTempK = 4850.f;
            Out.PrimaryBiomeTint = FLinearColor(1.10f, 0.98f, 0.80f, 1.f);
            Out.SecondaryBiomeTint = FLinearColor(0.72f, 0.78f, 0.56f, 1.f);
        }
        return Out;
    }
};
