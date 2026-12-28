#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.h"
#include "WW3FactionVisualRegistry.generated.h"

/**
 * 4 Architectural & Doctrinal Blocs across the 22 canonical playable nations (Wave 5 — North Star #3, P0-FAC-01).
 * Guarantees 0% cross-bloc building mesh reuse and unmistakable at-a-glance silhouettes.
 */
UENUM(BlueprintType)
enum class EWW3VisualBloc : uint8
{
    WesternNATO     = 0 UMETA(DisplayName = "Western NATO"),
    EasternEurasian = 1 UMETA(DisplayName = "Eastern Eurasian"),
    AxisResistance  = 2 UMETA(DisplayName = "Axis & Asymmetric"),
    IndoPacific     = 3 UMETA(DisplayName = "Indo-Pacific Maritime")
};

/**
 * 5 Distinct Infantry Role Silhouettes replacing legacy 3-pose ImportedFromBrowser/Models/sol_* assets.
 */
UENUM(BlueprintType)
enum class EWW3InfantryRole : uint8
{
    Rifleman  = 0,
    ATGM      = 1,
    Sniper    = 2,
    Engineer  = 3,
    Commander = 4
};

/**
 * Frozen Wave 5 Faction Identity, Town Hub, Replacement Unit, and GPU VAT Visual Registry.
 * Single authoritative source of truth shared by WW3RTSCore (Mass), WW3RTSUnits (Towns), WW3 (Entities/GameMode), and WW3RTSUI.
 */
struct WW3RTSCORE_API FWW3FactionVisualRegistry
{
    static FORCEINLINE EWW3VisualBloc ResolveBloc(FName FactionKey)
    {
        const FString FK = FactionKey.ToString().ToUpper();
        if (FK == TEXT("RU") || FK == TEXT("CN") || FK == TEXT("KP") || FK == TEXT("PK"))
        {
            return EWW3VisualBloc::EasternEurasian;
        }
        if (FK == TEXT("IR") || FK == TEXT("RS") || FK == TEXT("DW") || FK == TEXT("RV") || FK == TEXT("OB"))
        {
            return EWW3VisualBloc::AxisResistance;
        }
        if (FK == TEXT("IN") || FK == TEXT("JP") || FK == TEXT("KR"))
        {
            return EWW3VisualBloc::IndoPacific;
        }
        // US, GB, FR, DE, IL, UA, TR, SA, AE, EG
        return EWW3VisualBloc::WesternNATO;
    }

    static FORCEINLINE const TCHAR* GetBlocFolder(EWW3VisualBloc Bloc)
    {
        switch (Bloc)
        {
        case EWW3VisualBloc::WesternNATO:     return TEXT("West");
        case EWW3VisualBloc::EasternEurasian: return TEXT("East");
        case EWW3VisualBloc::AxisResistance:  return TEXT("Axis");
        case EWW3VisualBloc::IndoPacific:     return TEXT("Pac");
        default:                               return TEXT("West");
        }
    }

    static FORCEINLINE const TCHAR* GetBlocPrefix(EWW3VisualBloc Bloc)
    {
        switch (Bloc)
        {
        case EWW3VisualBloc::WesternNATO:     return TEXT("W");
        case EWW3VisualBloc::EasternEurasian: return TEXT("E");
        case EWW3VisualBloc::AxisResistance:  return TEXT("M");
        case EWW3VisualBloc::IndoPacific:     return TEXT("P");
        default:                               return TEXT("W");
        }
    }

    static FORCEINLINE FString NormalizeBuildingKey(FName BuildingKey)
    {
        const FString K = BuildingKey.ToString().ToLower().TrimStartAndEnd();
        if (K == TEXT("hq") || K == TEXT("barracks") || K == TEXT("factory") || K == TEXT("gen") ||
            K == TEXT("airfield") || K == TEXT("turret") || K == TEXT("sam") || K == TEXT("uplink") ||
            K == TEXT("radio") || K == TEXT("depot") || K == TEXT("econ") || K == TEXT("shipyard") ||
            K == TEXT("coast") || K == TEXT("tunnel") || K == TEXT("fort"))
        {
            return K;
        }
        if (K.Contains(TEXT("barrack"))) return TEXT("barracks");
        if (K.Contains(TEXT("fact")) || K.Contains(TEXT("war"))) return TEXT("factory");
        if (K.Contains(TEXT("power")) || K.Contains(TEXT("gen")) || K.Contains(TEXT("react"))) return TEXT("gen");
        if (K.Contains(TEXT("air"))) return TEXT("airfield");
        if (K.Contains(TEXT("sam")) || K.Contains(TEXT("aa"))) return TEXT("sam");
        if (K.Contains(TEXT("turret")) || K.Contains(TEXT("bunk")) || K.Contains(TEXT("def"))) return TEXT("turret");
        if (K.Contains(TEXT("radar")) || K.Contains(TEXT("radio")) || K.Contains(TEXT("comms"))) return TEXT("radio");
        if (K.Contains(TEXT("ship")) || K.Contains(TEXT("dock")) || K.Contains(TEXT("port"))) return TEXT("shipyard");
        if (K.Contains(TEXT("coast"))) return TEXT("coast");
        if (K.Contains(TEXT("tunnel"))) return TEXT("tunnel");
        if (K.Contains(TEXT("fort"))) return TEXT("fort");
        if (K.Contains(TEXT("depot")) || K.Contains(TEXT("supply"))) return TEXT("depot");
        if (K.Contains(TEXT("econ")) || K.Contains(TEXT("market")) || K.Contains(TEXT("bazaar"))) return TEXT("econ");
        if (K.Contains(TEXT("uplink")) || K.Contains(TEXT("super")) || K.Contains(TEXT("silo")) || K.Contains(TEXT("missile"))) return TEXT("uplink");
        return TEXT("hq");
    }

    /**
     * Returns the zero-overlap architectural building StaticMesh package path for (FactionKey, BuildingKey).
     * 4 blocs x 15 building types = 60 distinct StaticMesh assets under /Game/Assets/Blocs/.
     */
    static FORCEINLINE FString ResolveBuildingMeshPath(FName FactionKey, FName BuildingKey)
    {
        const EWW3VisualBloc Bloc = ResolveBloc(FactionKey);
        const FString NormKey = NormalizeBuildingKey(BuildingKey);
        return FString::Printf(TEXT("/Game/Assets/Blocs/%s/SM_WW3_%s_%s"), GetBlocFolder(Bloc), GetBlocPrefix(Bloc), *NormKey);
    }

    /**
     * Returns the distinct Tier 1 / Tier 2 / Tier 3 Territorial Town Hub StaticMesh package path.
     */
    static FORCEINLINE FString ResolveTownTierMeshPath(EWW3TownTier Tier)
    {
        switch (Tier)
        {
        case EWW3TownTier::Outpost:       return TEXT("/Game/Assets/Towns/SM_WW3_Town_T1_Outpost");
        case EWW3TownTier::LogisticsTown: return TEXT("/Game/Assets/Towns/SM_WW3_Town_T2_Logistics");
        case EWW3TownTier::RegionalHub:   return TEXT("/Game/Assets/Towns/SM_WW3_Town_T3_RegionalHub");
        default:                          return TEXT("/Game/Assets/Towns/SM_WW3_Town_T1_Outpost");
        }
    }

    /**
     * Maps any infantry unit key / class / leader flag to one of 5 unmistakable infantry role silhouettes.
     */
    static FORCEINLINE EWW3InfantryRole ResolveInfantryRole(FName UnitKey, FName Cls, bool bLeader, bool bForceCommander = false)
    {
        if (bLeader || bForceCommander)
        {
            return EWW3InfantryRole::Commander;
        }
        const FString K = UnitKey.ToString().ToLower();
        const FString C = Cls.ToString().ToLower();
        if (K == TEXT("cleric") || K.Contains(TEXT("cleric")) || K.Contains(TEXT("hero")) || K.Contains(TEXT("leader")) || K.Contains(TEXT("cmd")) || K.Contains(TEXT("ayatollah")) || K.Contains(TEXT("general")))
        {
            return EWW3InfantryRole::Commander;
        }
        if (K == TEXT("at") || K.Contains(TEXT("atgm")) || K.Contains(TEXT("rpg")) || K.Contains(TEXT("javelin")) || K.Contains(TEXT("aa_inf")) || K.Contains(TEXT("manpad")) || K.Contains(TEXT("mortar")) || C == TEXT("at"))
        {
            return EWW3InfantryRole::ATGM;
        }
        if (K.Contains(TEXT("snip")) || K.Contains(TEXT("recon")) || K.Contains(TEXT("spy")) || K.Contains(TEXT("scout")) || K.Contains(TEXT("infil")) || K.Contains(TEXT("drone_op")))
        {
            return EWW3InfantryRole::Sniper;
        }
        if (K.Contains(TEXT("eng")) || K.Contains(TEXT("medic")) || K.Contains(TEXT("sapper")) || K.Contains(TEXT("repair")) || K.Contains(TEXT("tech")))
        {
            return EWW3InfantryRole::Engineer;
        }
        return EWW3InfantryRole::Rifleman;
    }

    static FORCEINLINE FString ResolveInfantryRoleMeshPath(EWW3InfantryRole Role)
    {
        switch (Role)
        {
        case EWW3InfantryRole::Rifleman:  return TEXT("/Game/Assets/Infantry/SM_WW3_Inf_Rifleman");
        case EWW3InfantryRole::ATGM:      return TEXT("/Game/Assets/Infantry/SM_WW3_Inf_ATGM");
        case EWW3InfantryRole::Sniper:    return TEXT("/Game/Assets/Infantry/SM_WW3_Inf_Sniper");
        case EWW3InfantryRole::Engineer:  return TEXT("/Game/Assets/Infantry/SM_WW3_Inf_Engineer");
        case EWW3InfantryRole::Commander: return TEXT("/Game/Assets/Infantry/SM_WW3_Inf_Commander");
        default:                          return TEXT("/Game/Assets/Infantry/SM_WW3_Inf_Rifleman");
        }
    }

    /**
     * Resolves clean realistic replacements for audit-flagged broken/cartoon/legacy mesh keys.
     * Returns empty string when the caller's existing BakedModels/Turrets mesh is already AAA-ready.
     */
    static FORCEINLINE FString ResolveUnitReplacementMeshPath(const FString& RawMeshKey, FName FactionKey, FName UnitKey)
    {
        const FString Low = RawMeshKey.ToLower();
        const FString UK = UnitKey.ToString().ToLower();
        if (Low.Contains(TEXT("importedfrombrowser/models/sol_")))
        {
            return ResolveInfantryRoleMeshPath(ResolveInfantryRole(UnitKey, NAME_None, false));
        }
        if (Low.Contains(TEXT("toontank")))
        {
            return TEXT("/Game/Assets/Units/SM_WW3_Unit_HeavyMBT");
        }
        if (Low.Contains(TEXT("/hero/")) || Low.EndsWith(TEXT("/hero")))
        {
            return TEXT("/Game/Assets/Infantry/SM_WW3_Inf_Commander");
        }
        if (Low.Contains(TEXT("m_cbat")) || Low.Contains(TEXT("m_spb")))
        {
            return TEXT("/Game/Assets/Units/SM_WW3_Unit_Gunboat");
        }
        if (Low.Contains(TEXT("m_frw")) || Low.Contains(TEXT("m_fre")))
        {
            return TEXT("/Game/Assets/Units/SM_WW3_Unit_Frigate");
        }
        if (Low.Contains(TEXT("m_subm")) || Low.Contains(TEXT("m_sube")) || Low.Contains(TEXT("m_subw")) || UK == TEXT("sub"))
        {
            const EWW3VisualBloc Bloc = ResolveBloc(FactionKey);
            return (Bloc == EWW3VisualBloc::EasternEurasian || Bloc == EWW3VisualBloc::AxisResistance)
                ? TEXT("/Game/Assets/Units/SM_WW3_Unit_Submarine_E")
                : TEXT("/Game/Assets/Units/SM_WW3_Unit_Submarine_W");
        }
        if (Low.Contains(TEXT("technical")))
        {
            return TEXT("/Game/Assets/Units/SM_WW3_Unit_Technical");
        }
        // P3 live-spec unit & building fallbacks (zero cube/invisible fallbacks)
        if (UK == TEXT("overlord") || UK == TEXT("super_tank"))
        {
            return TEXT("/Game/Assets/Cycle8/SM_WW3_Unit_SuperTank_HD");
        }
        if (UK == TEXT("ac130"))
        {
            return TEXT("/Game/Assets/Cycle7/SM_WW3_Unit_HeavyBomber_HD");
        }
        if (UK == TEXT("c17") || UK == TEXT("heavylift"))
        {
            return TEXT("/Game/Assets/Cycle8/SM_WW3_Unit_Airlift_HD");
        }
        if (UK == TEXT("dcarrier") || UK == TEXT("drone_carrier"))
        {
            return TEXT("/Game/Assets/Cycle1/SM_WW3_Unit_DroneCarrier_HD");
        }
        if (UK == TEXT("uav"))
        {
            return TEXT("/Game/Assets/Cycle1/SM_WW3_Drone_Reaper");
        }
        if (UK == TEXT("cleric"))
        {
            return ResolveLeaderMeshPath(FactionKey);
        }
        if (UK == TEXT("bunker"))
        {
            return TEXT("/Game/Assets/Cycle9/SM_WW3_Def_AutocannonBunker_HD");
        }
        return FString();
    }

    /** Per-nation real-figure Force Commander StaticMesh path (/Game/Assets/Leaders/SM_WW3_Leader_<NAT>). */
    static FORCEINLINE FString ResolveLeaderMeshPath(FName FactionKey)
    {
        const FString FK = FactionKey.ToString().ToUpper().TrimStartAndEnd();
        if (FK == TEXT("IR") || FK == TEXT("RS") || FK == TEXT("DW") || FK == TEXT("RV") || FK == TEXT("OB") ||
            FK == TEXT("US") || FK == TEXT("GB") || FK == TEXT("FR") || FK == TEXT("DE") || FK == TEXT("IL") || FK == TEXT("UA") ||
            FK == TEXT("RU") || FK == TEXT("CN") || FK == TEXT("KP") ||
            FK == TEXT("IN") || FK == TEXT("JP") || FK == TEXT("KR") || FK == TEXT("PK") ||
            FK == TEXT("SA") || FK == TEXT("AE") || FK == TEXT("TR") || FK == TEXT("EG"))
        {
            return FString::Printf(TEXT("/Game/Assets/Leaders/SM_WW3_Leader_%s"), *FK);
        }
        return TEXT("/Game/Assets/Infantry/SM_WW3_Inf_Commander");
    }

    /** Authentic per-nation photorealistic military vehicle camouflage/hull paint tint (low saturation, grounded PBR). */
    static FORCEINLINE FLinearColor GetNationVehicleCamoTint(FName FactionKey)
    {
        const FString FK = FactionKey.ToString().ToUpper();
        // Western / NATO + European
        if (FK == TEXT("US")) return FLinearColor(0.96f, 0.90f, 0.78f, 1.f); // US CARC Desert Tan
        if (FK == TEXT("GB")) return FLinearColor(0.84f, 0.84f, 0.72f, 1.f); // British Light Stone / Olive
        if (FK == TEXT("FR")) return FLinearColor(0.76f, 0.79f, 0.71f, 1.f); // French Terre de France Khaki-Grey
        if (FK == TEXT("DE")) return FLinearColor(0.62f, 0.68f, 0.56f, 1.f); // Bundeswehr Bronzegrün Olive
        if (FK == TEXT("IL")) return FLinearColor(0.74f, 0.75f, 0.69f, 1.f); // IDF Sinai Grey-Green
        if (FK == TEXT("UA")) return FLinearColor(0.68f, 0.75f, 0.57f, 1.f); // ZSU Pixel Steppe Olive
        // Axis & Asymmetric
        if (FK == TEXT("IR")) return FLinearColor(0.82f, 0.79f, 0.64f, 1.f); // IRGC Khaki-Olive
        if (FK == TEXT("RS")) return FLinearColor(0.64f, 0.70f, 0.55f, 1.f); // South Lebanon Pine-Olive
        if (FK == TEXT("DW")) return FLinearColor(0.92f, 0.80f, 0.60f, 1.f); // Yemen Ochre-Sandstone
        if (FK == TEXT("RV")) return FLinearColor(0.85f, 0.78f, 0.64f, 1.f); // Tigris Marsh Tan-Olive
        if (FK == TEXT("OB")) return FLinearColor(0.68f, 0.69f, 0.65f, 1.f); // Urban Ash-Olive
        // Eastern Eurasian
        if (FK == TEXT("RU")) return FLinearColor(0.56f, 0.64f, 0.54f, 1.f); // Russian EMR Dark Taiga Green
        if (FK == TEXT("CN")) return FLinearColor(0.58f, 0.67f, 0.64f, 1.f); // PLA Type-21 Pine-Teal
        if (FK == TEXT("KP")) return FLinearColor(0.54f, 0.62f, 0.49f, 1.f); // KPA Deep Forest Green
        // Indo-Pacific
        if (FK == TEXT("IN")) return FLinearColor(0.76f, 0.74f, 0.58f, 1.f); // Indian Army Olive-Khaki
        if (FK == TEXT("JP")) return FLinearColor(0.55f, 0.64f, 0.52f, 1.f); // JGSDF Deep Forest Green
        if (FK == TEXT("KR")) return FLinearColor(0.63f, 0.68f, 0.60f, 1.f); // ROK Granite Olive-Grey
        if (FK == TEXT("PK")) return FLinearColor(0.86f, 0.80f, 0.64f, 1.f); // Pakistan Desert Khaki
        // Middle East Regional
        if (FK == TEXT("SA")) return FLinearColor(0.98f, 0.90f, 0.72f, 1.f); // Saudi Royal Sand
        if (FK == TEXT("AE")) return FLinearColor(0.90f, 0.86f, 0.76f, 1.f); // UAE Clean Pale Sandstone
        if (FK == TEXT("TR")) return FLinearColor(0.72f, 0.74f, 0.62f, 1.f); // Turkish Anatolian Olive-Tan
        if (FK == TEXT("EG")) return FLinearColor(0.93f, 0.84f, 0.66f, 1.f); // Egyptian Sinai Ochre-Tan
        return FLinearColor(0.82f, 0.82f, 0.78f, 1.f);
    }

    /** GPU Vertex Animation Texture (VAT) Mass Soldier StaticMesh, Position Texture, and Material paths. */
    static FORCEINLINE FString GetMassSoldierVATMeshPath()     { return TEXT("/Game/Assets/Infantry/SM_WW3_MassSoldier_VAT"); }
    static FORCEINLINE FString GetMassSoldierVATTexturePath()  { return TEXT("/Game/Assets/Infantry/T_WW3_Soldier_VAT_Pos"); }
    static FORCEINLINE FString GetMassSoldierVATMaterialPath() { return TEXT("/Game/Materials/M_WW3_Soldier_VAT"); }

    /**
     * Packs animation state [0=Idle, 1=Sprint, 2=Crouch/Fire] + normalized cycle phase [0..1) into PerInstanceCustomData[1].
     * Encoding: CustomData[1] = float(StateIdx) + Frac(Phase01) * 0.99f
     * The GPU VAT shader decodes State = floor(CustomData[1]) and Phase = frac(CustomData[1]).
     */
    static FORCEINLINE float PackVATStatePhase(int32 AnimStateIdx, float Phase01)
    {
        const int32 ClampedState = FMath::Clamp(AnimStateIdx, 0, 3);
        const float WrappedPhase = FMath::Frac(FMath::Abs(Phase01));
        return static_cast<float>(ClampedState) + WrappedPhase * 0.99f;
    }

    /** Resolves real 2D faction flag texture package path (/Game/UI/Flags/T_Flag_<CODE>) for all 22 canonical nations. */
    static FORCEINLINE FString ResolveFlagTexturePath(FName FactionKey)
    {
        const FString FK = FactionKey.ToString().ToUpper().TrimStartAndEnd();
        if (FK == TEXT("IR") || FK == TEXT("RS") || FK == TEXT("DW") || FK == TEXT("RV") || FK == TEXT("OB") ||
            FK == TEXT("US") || FK == TEXT("GB") || FK == TEXT("FR") || FK == TEXT("DE") || FK == TEXT("IL") || FK == TEXT("UA") ||
            FK == TEXT("RU") || FK == TEXT("CN") || FK == TEXT("KP") ||
            FK == TEXT("IN") || FK == TEXT("JP") || FK == TEXT("KR") || FK == TEXT("PK") ||
            FK == TEXT("SA") || FK == TEXT("AE") || FK == TEXT("TR") || FK == TEXT("EG"))
        {
            return FString::Printf(TEXT("/Game/UI/Flags/T_Flag_%s"), *FK);
        }
        return FString();
    }

    /** Bespoke per-nation military uniform dress color for rigged 3D Chiefs of Staff. */
    static FORCEINLINE FLinearColor GetCommanderUniformColor(FName FactionKey)
    {
        const FString FK = FactionKey.ToString().ToUpper().TrimStartAndEnd();
        if (FK == TEXT("US")) return FLinearColor(0.11f, 0.17f, 0.30f, 1.f); // Dan Caine — USAF navy blue
        if (FK == TEXT("GB")) return FLinearColor(0.24f, 0.31f, 0.38f, 1.f); // Knighton — RAF blue-grey
        if (FK == TEXT("DE")) return FLinearColor(0.32f, 0.34f, 0.33f, 1.f); // Breuer — Bundeswehr grey
        if (FK == TEXT("FR")) return FLinearColor(0.24f, 0.27f, 0.23f, 1.f); // French dark dress olive-grey
        if (FK == TEXT("IL")) return FLinearColor(0.33f, 0.36f, 0.24f, 1.f); // Zamir — IDF olive
        if (FK == TEXT("UA")) return FLinearColor(0.31f, 0.37f, 0.25f, 1.f); // Ukrainian field olive
        if (FK == TEXT("RU")) return FLinearColor(0.29f, 0.33f, 0.27f, 1.f); // Gerasimov — Russian olive-gray
        if (FK == TEXT("CN")) return FLinearColor(0.14f, 0.24f, 0.16f, 1.f); // Zhang — PLA dark green
        if (FK == TEXT("KP")) return FLinearColor(0.42f, 0.39f, 0.27f, 1.f); // Ri — KPA khaki
        if (FK == TEXT("IN")) return FLinearColor(0.30f, 0.35f, 0.22f, 1.f); // Subramani — Indian CDS olive
        if (FK == TEXT("JP")) return FLinearColor(0.11f, 0.18f, 0.31f, 1.f); // Uchikura — JASDF navy
        if (FK == TEXT("KR")) return FLinearColor(0.16f, 0.26f, 0.18f, 1.f); // Kim — ROK dark green
        if (FK == TEXT("PK")) return FLinearColor(0.31f, 0.36f, 0.23f, 1.f); // Munir — Pakistan olive
        if (FK == TEXT("IR")) return FLinearColor(0.29f, 0.33f, 0.21f, 1.f); // Abdollahi — IRGC olive
        if (FK == TEXT("SA")) return FLinearColor(0.76f, 0.72f, 0.62f, 1.f); // Ruwaili — Saudi dress/ghutra tones
        if (FK == TEXT("AE")) return FLinearColor(0.20f, 0.22f, 0.24f, 1.f); // Mazrouei — UAE dark dress
        if (FK == TEXT("TR")) return FLinearColor(0.28f, 0.34f, 0.22f, 1.f); // Bayraktaroglu — Turkish olive
        if (FK == TEXT("EG")) return FLinearColor(0.48f, 0.43f, 0.30f, 1.f); // Khalifa — Egyptian khaki
        if (FK == TEXT("RS") || FK == TEXT("DW") || FK == TEXT("RV") || FK == TEXT("OB"))
            return FLinearColor(0.32f, 0.34f, 0.24f, 1.f);                   // Abu Issa / Madani / Hamidawi / Awda — tactical olive
        return FLinearColor(0.28f, 0.32f, 0.24f, 1.f);
    }

    /** Secondary peaked cap / beret / trim accent for rigged 3D Chiefs of Staff. */
    static FORCEINLINE FLinearColor GetCommanderAccentColor(FName FactionKey)
    {
        const FString FK = FactionKey.ToString().ToUpper().TrimStartAndEnd();
        if (FK == TEXT("RU")) return FLinearColor(0.68f, 0.12f, 0.12f, 1.f); // Russian red cap band/accent
        if (FK == TEXT("SA")) return FLinearColor(0.86f, 0.84f, 0.78f, 1.f); // Ghutra white/sand accent
        if (FK == TEXT("AE")) return FLinearColor(0.76f, 0.62f, 0.22f, 1.f); // Gold trim
        if (FK == TEXT("US") || FK == TEXT("JP")) return FLinearColor(0.08f, 0.12f, 0.24f, 1.f);
        if (FK == TEXT("GB")) return FLinearColor(0.18f, 0.24f, 0.32f, 1.f);
        return GetCommanderUniformColor(FactionKey);
    }

    /** Bloc-specific subtle architectural trim tint (low saturation so realistic PBR materials lead). */
    static FORCEINLINE FLinearColor GetBlocAccentColor(EWW3VisualBloc Bloc)
    {
        switch (Bloc)
        {
        case EWW3VisualBloc::WesternNATO:     return FLinearColor(0.26f, 0.31f, 0.24f, 1.f); // Olive-drab NATO
        case EWW3VisualBloc::EasternEurasian: return FLinearColor(0.22f, 0.27f, 0.22f, 1.f); // Soviet dark forest-grey
        case EWW3VisualBloc::AxisResistance:  return FLinearColor(0.42f, 0.36f, 0.26f, 1.f); // Desert sandstone-khaki
        case EWW3VisualBloc::IndoPacific:     return FLinearColor(0.25f, 0.30f, 0.35f, 1.f); // Naval slate-steel
        default:                               return FLinearColor(0.28f, 0.30f, 0.27f, 1.f);
        }
    }
};
