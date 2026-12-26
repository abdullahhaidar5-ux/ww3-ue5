#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.h"
#include "WW3ScaleTable.generated.h"

/**
 * Authoritative Company of Heroes Metric Scale Table (Wave 4 — North Star #2, P0-VIS-02).
 * Single source of truth consumed by AWW3Entity, AWW3CapturableActor, AWW3TownSectorActor,
 * AWW3PlayerController build ghost, and UWW3MassBattleSubsystem so buildings properly dwarf tanks (2.1x-3.2x).
 */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3ScaleTable
{
    GENERATED_BODY()

    // Authoritative real-world metric targets (in Unreal cm)
    static constexpr float InfantryHeightCm       = 178.f;
    static constexpr float LeaderHeightCm         = 186.f;
    static constexpr float LightVehicleLengthCm   = 490.f;  // Hilux, Humvee, Jeep
    static constexpr float UtilityVehicleLengthCm = 560.f;  // Dozer, Supply Truck
    static constexpr float IFVAndArtyLengthCm     = 670.f;  // IFV, APC, SPH, AA, SAM
    static constexpr float MBTLengthCm            = 740.f;  // Abrams, T-90, Karrar, Leo2
    static constexpr float SuperTankLengthCm      = 840.f;
    static constexpr float ReconDroneSpanCm       = 220.f;  // Realistic UAV (no longer 6m!)
    static constexpr float HelicopterLengthCm     = 1240.f;
    static constexpr float FighterJetLengthCm     = 1480.f;
    static constexpr float PatrolBoatLengthCm     = 1150.f;
    static constexpr float WarshipLengthCm        = 2200.f;

    // CoH Building Proportions (2.1x - 4.3x MBT length!)
    static constexpr float TurretFootprintCm      = 460.f;
    static constexpr float UtilityBldFootprintCm  = 1180.f; // Gen, Depot, Econ, Tunnel, Radio
    static constexpr float BarracksFootprintCm    = 1580.f; // 2.13x MBT
    static constexpr float WarFactoryFootprintCm  = 2080.f; // 2.81x MBT
    static constexpr float CommandHQFootprintCm   = 2360.f; // 3.19x MBT
    static constexpr float SuperweaponFootprintCm = 1920.f; // Uplink, Fort, Coast
    static constexpr float ShipyardFootprintCm    = 2650.f; // Longer than warships
    static constexpr float AirfieldFootprintCm    = 3200.f; // 2.16x fighter jet

    // Strategic Capturables & 3-Tier Town Hubs
    static constexpr float OilDerrickSizeCm       = 1050.f;
    static constexpr float QuarryMineSizeCm       = 1180.f;
    static constexpr float PowerPlantHospitalCm   = 1320.f;
    static constexpr float TownTier1SizeCm        = 1480.f;
    static constexpr float TownTier2SizeCm        = 1960.f;
    static constexpr float TownTier3SizeCm        = 2480.f;

    static FORCEINLINE float ResolveBuildingSizeCm(FName BuildingKey, float LegacyFootprintPx = 60.f)
    {
        const FString K = BuildingKey.ToString().ToLower();
        if (K == TEXT("hq"))                                       return CommandHQFootprintCm;
        if (K == TEXT("airfield"))                                 return AirfieldFootprintCm;
        if (K == TEXT("shipyard"))                                 return ShipyardFootprintCm;
        if (K == TEXT("factory"))                                  return WarFactoryFootprintCm;
        if (K == TEXT("barracks"))                                 return BarracksFootprintCm;
        if (K == TEXT("uplink") || K == TEXT("fort") || K == TEXT("coast")) return SuperweaponFootprintCm;
        if (K == TEXT("turret") || K == TEXT("sam"))               return TurretFootprintCm;
        if (K == TEXT("gen") || K == TEXT("depot") || K == TEXT("econ") || K == TEXT("tunnel") || K == TEXT("radio"))
            return UtilityBldFootprintCm;
        return FMath::Clamp(LegacyFootprintPx * 22.f, 950.f, 2600.f);
    }

    static FORCEINLINE float ResolveVehicleSizeCm(FName UnitKey, FName Cls, float LegacyRadiusPx = 12.f)
    {
        const FString K = UnitKey.ToString().ToLower();
        const FString C = Cls.ToString().ToLower();
        if (K.Contains(TEXT("super")) || K == TEXT("dtank"))       return SuperTankLengthCm;
        if (K == TEXT("tank") || C == TEXT("tank"))                return MBTLengthCm;
        if (K == TEXT("dozer") || K == TEXT("harv") || K == TEXT("ammot")) return UtilityVehicleLengthCm;
        if (K == TEXT("jeep") || K == TEXT("atgm") || K == TEXT("raidlead") || K.Contains(TEXT("hilux")))
            return LightVehicleLengthCm;
        if (K.Contains(TEXT("arty")) || K == TEXT("ifv") || K == TEXT("apc") || K == TEXT("aa") || K == TEXT("sam") || K == TEXT("dsam") || K == TEXT("ew") || K == TEXT("idome") || K == TEXT("cbr"))
            return IFVAndArtyLengthCm;
        return FMath::Clamp(LegacyRadiusPx * 48.f, 480.f, 820.f);
    }

    static FORCEINLINE float ResolveAircraftSizeCm(FName UnitKey)
    {
        const FString K = UnitKey.ToString().ToLower();
        if (K.Contains(TEXT("drone")) || K == TEXT("tb2"))         return ReconDroneSpanCm;
        if (K.Contains(TEXT("heli")) || K.Contains(TEXT("gunship")) || K == TEXT("airlift")) return HelicopterLengthCm;
        return FighterJetLengthCm;
    }

    static FORCEINLINE float ResolveNavalSizeCm(FName UnitKey)
    {
        const FString K = UnitKey.ToString().ToLower();
        if (K == TEXT("boat") || K == TEXT("fast") || K == TEXT("minel") || K == TEXT("sweep") || K == TEXT("lander"))
            return PatrolBoatLengthCm;
        return WarshipLengthCm;
    }

    static FORCEINLINE float ResolveCapturableSizeCm(EWW3CapturableKind Kind)
    {
        switch (Kind)
        {
        case EWW3CapturableKind::OilDerrick:    return OilDerrickSizeCm;
        case EWW3CapturableKind::Quarry:        return QuarryMineSizeCm;
        case EWW3CapturableKind::Mine:          return QuarryMineSizeCm;
        case EWW3CapturableKind::PowerPlant:    return PowerPlantHospitalCm;
        case EWW3CapturableKind::FieldHospital: return PowerPlantHospitalCm;
        default:                                return QuarryMineSizeCm;
        }
    }

    static FORCEINLINE float ResolveTownSizeCm(EWW3TownTier Tier)
    {
        switch (Tier)
        {
        case EWW3TownTier::Outpost:       return TownTier1SizeCm;
        case EWW3TownTier::LogisticsTown: return TownTier2SizeCm;
        case EWW3TownTier::RegionalHub:   return TownTier3SizeCm;
        default:                          return TownTier1SizeCm;
        }
    }
};
