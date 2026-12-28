#include "WW3PhysicsSubsystem.h"
#include "WW3CombatRules.h"
#include "WW3LockstepSubsystem.h"
#include "Engine/World.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "EngineUtils.h"

void UWW3PhysicsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    WindVelocityUU = FVector(110.f, 45.f, 0.f);
}

void UWW3PhysicsSubsystem::SetWeatherWind(FName WeatherKey)
{
    if (WeatherKey == TEXT("sandstorm"))      WindVelocityUU = FVector(680.f, 290.f, 0.f);
    else if (WeatherKey == TEXT("storm"))     WindVelocityUU = FVector(560.f, -340.f, 0.f);
    else if (WeatherKey == TEXT("rain"))      WindVelocityUU = FVector(280.f, 140.f, 0.f);
    else if (WeatherKey == TEXT("snow"))      WindVelocityUU = FVector(320.f, -180.f, 0.f);
    else                                      WindVelocityUU = FVector(110.f, 45.f, 0.f);
}

FWW3VehiclePhysicsParams UWW3PhysicsSubsystem::GetVehiclePhysicsParams(FName UnitCls, FName ArmorClass, float VisualRadiusUU)
{
    FWW3VehiclePhysicsParams P;
    P.HalfLengthUU = FMath::Clamp(VisualRadiusUU * 0.78f, 140.f, 380.f);
    P.HalfWidthUU  = FMath::Clamp(VisualRadiusUU * 0.44f, 85.f, 210.f);

    if (UnitCls == TEXT("tank") || ArmorClass == TEXT("heavy"))
    {
        // Main Battle Tank (~55 tons, neutral-steer tracks, heavy recoil squat & crisp brake dive)
        P.MassTons            = 56.f;
        P.MaxAccelUU          = 310.f;
        P.MaxBrakeUU          = 640.f;
        P.TurnRateDegSec      = 92.f;
        P.LateralGrip         = 8.5f;
        P.bTrackedNeutralTurn = true;
        P.SuspensionK         = 26.f;
        P.SuspensionC         = 5.6f;
        P.AccelSquatGain      = 0.0125f;
        P.TurnRollGain        = 0.052f;
        P.CannonRecoilPitch   = 9.2f;
    }
    else if (UnitCls == TEXT("arty") || UnitCls == TEXT("aa"))
    {
        // Self-propelled artillery / heavy SAM (~38 tons, dramatic recoil rock)
        P.MassTons            = 38.f;
        P.MaxAccelUU          = 260.f;
        P.MaxBrakeUU          = 520.f;
        P.TurnRateDegSec      = 78.f;
        P.LateralGrip         = 7.5f;
        P.bTrackedNeutralTurn = true;
        P.SuspensionK         = 22.f;
        P.SuspensionC         = 5.0f;
        P.AccelSquatGain      = 0.014f;
        P.TurnRollGain        = 0.068f;
        P.CannonRecoilPitch   = 11.8f;
    }
    else if (UnitCls == TEXT("dozer"))
    {
        // Armored bulldozer (~28 tons, high torque)
        P.MassTons            = 28.f;
        P.MaxAccelUU          = 340.f;
        P.MaxBrakeUU          = 680.f;
        P.TurnRateDegSec      = 105.f;
        P.LateralGrip         = 9.0f;
        P.bTrackedNeutralTurn = true;
        P.SuspensionK         = 36.f;
        P.SuspensionC         = 7.4f;
        P.CannonRecoilPitch   = 2.0f;
    }
    else if (UnitCls == TEXT("harv") || UnitCls == TEXT("ammot"))
    {
        // 6x6 Military supply truck (~12 tons, wheeled softer suspension)
        P.MassTons            = 12.f;
        P.MaxAccelUU          = 420.f;
        P.MaxBrakeUU          = 580.f;
        P.TurnRateDegSec      = 118.f;
        P.LateralGrip         = 5.4f;
        P.bTrackedNeutralTurn = false;
        P.SuspensionK         = 32.f;
        P.SuspensionC         = 5.2f;
        P.AccelSquatGain      = 0.013f;
        P.TurnRollGain        = 0.085f;
        P.CannonRecoilPitch   = 2.5f;
    }
    else if (UnitCls == TEXT("jeep") || UnitCls == TEXT("raidlead") || UnitCls == TEXT("atgm"))
    {
        // Fast tactical pickup / Humvee (~3.4 tons, lively suspension & drift!)
        P.MassTons            = 3.4f;
        P.MaxAccelUU          = 680.f;
        P.MaxBrakeUU          = 820.f;
        P.TurnRateDegSec      = 168.f;
        P.LateralGrip         = 4.6f;
        P.bTrackedNeutralTurn = false;
        P.SuspensionK         = 42.f;
        P.SuspensionC         = 5.6f;
        P.AccelSquatGain      = 0.015f;
        P.TurnRollGain        = 0.11f;
        P.CannonRecoilPitch   = 4.2f;
    }
    else
    {
        // IFV / APC (~22 tons)
        P.MassTons            = 22.f;
        P.MaxAccelUU          = 460.f;
        P.MaxBrakeUU          = 680.f;
        P.TurnRateDegSec      = 122.f;
        P.LateralGrip         = 6.4f;
        P.bTrackedNeutralTurn = true;
        P.SuspensionK         = 30.f;
        P.SuspensionC         = 5.6f;
        P.AccelSquatGain      = 0.015f;
        P.TurnRollGain        = 0.088f;
        P.CannonRecoilPitch   = 6.4f;
    }
    return P;
}

void UWW3PhysicsSubsystem::GetWeaponBallisticProfile(
    FName WeaponType, bool bHeavySplash,
    float& OutMuzzleSpeedUU, float& OutDragCoeff, float& OutGravityScale, bool& bOutHighArc)
{
    bOutHighArc = false;
    if (WeaponType == TEXT("arty") || WeaponType == TEXT("mortar") || WeaponType == TEXT("howitzer")
        || WeaponType == TEXT("spg") || WeaponType == TEXT("artillery")
        || WeaponType == TEXT("shell_arty") || WeaponType == TEXT("shell_mortar")
        || (WeaponType == TEXT("shell") && bHeavySplash))
    {
        OutMuzzleSpeedUU = 3600.f;
        OutDragCoeff     = 0.000016f;
        OutGravityScale  = 1.40f;
        bOutHighArc      = true;
    }
    else if (WeaponType == TEXT("bomb") || WeaponType == TEXT("jdam") || WeaponType == TEXT("paveway") || WeaponType == TEXT("fab"))
    {
        // Aircraft free-fall bomb drop (gravity-driven arc with forward release momentum)
        OutMuzzleSpeedUU = 1800.f;
        OutDragCoeff     = 0.000012f;
        OutGravityScale  = 1.15f;
        bOutHighArc      = false;
    }
    else if (WeaponType == TEXT("torp") || WeaponType == TEXT("torpedo"))
    {
        // Surface-skimming underwater torpedo run (zero gravity, steady hydrodynamic propulsion)
        OutMuzzleSpeedUU = 1650.f;
        OutDragCoeff     = 0.000004f;
        OutGravityScale  = 0.0f;
        bOutHighArc      = false;
    }
    else if (WeaponType == TEXT("bb") || WeaponType == TEXT("super") || WeaponType == TEXT("ballistic")
        || WeaponType == TEXT("shahab") || WeaponType == TEXT("icbm") || WeaponType == TEXT("iskander")
        || WeaponType == TEXT("hwasong") || WeaponType == TEXT("df") || WeaponType == TEXT("shaheen")
        || WeaponType == TEXT("tayfun") || WeaponType == TEXT("hyunmoo") || WeaponType == TEXT("qadr")
        || WeaponType == TEXT("khorramshahr"))
    {
        OutMuzzleSpeedUU = 4400.f;
        OutDragCoeff     = 0.000006f;
        OutGravityScale  = 0.95f;
        bOutHighArc      = true;
    }
    else if (WeaponType == TEXT("sam") || WeaponType == TEXT("aa") || WeaponType == TEXT("patriot")
        || WeaponType == TEXT("s400") || WeaponType == TEXT("tor"))
    {
        // Supersonic interceptor SAM (booster ramps to Mach 2.5+ in flight)
        OutMuzzleSpeedUU = 6200.f;
        OutDragCoeff     = 0.000005f;
        OutGravityScale  = 0.12f;
    }
    else if (WeaponType == TEXT("missile") || WeaponType == TEXT("cruise") || WeaponType == TEXT("tomahawk")
        || WeaponType == TEXT("kalibr") || WeaponType == TEXT("scalp") || WeaponType == TEXT("stormshadow")
        || WeaponType == TEXT("storm") || WeaponType == TEXT("taurus") || WeaponType == TEXT("neptune")
        || WeaponType == TEXT("brahmos"))
    {
        OutMuzzleSpeedUU = 4600.f;
        OutDragCoeff     = 0.000007f;
        OutGravityScale  = 0.35f;
        bOutHighArc      = true;
    }
    else if (WeaponType == TEXT("atgm") || WeaponType == TEXT("tow") || WeaponType == TEXT("kornet"))
    {
        // Wire-guided direct-flight ATGM (smooth slight loft straight into target hull)
        OutMuzzleSpeedUU = 3900.f;
        OutDragCoeff     = 0.000008f;
        OutGravityScale  = 0.14f;
    }
    else if (WeaponType == TEXT("at") || WeaponType == TEXT("javelin"))
    {
        // Javelin top-attack ATGM (lofted cruise then steep roof dive)
        OutMuzzleSpeedUU = 4200.f;
        OutDragCoeff     = 0.000010f;
        OutGravityScale  = 0.28f;
    }
    else if (WeaponType == TEXT("rocket") || WeaponType == TEXT("boom") || WeaponType == TEXT("mlrs")
        || WeaponType == TEXT("grad") || WeaponType == TEXT("himars") || WeaponType == TEXT("rpg"))
    {
        OutMuzzleSpeedUU = 4800.f;
        OutDragCoeff     = 0.000018f;
        OutGravityScale  = 0.42f;
    }
    else if (WeaponType == TEXT("tank") || WeaponType == TEXT("cannon") || WeaponType == TEXT("ap")
        || WeaponType == TEXT("he") || WeaponType == TEXT("sabot")
        || (WeaponType == TEXT("shell") && !bHeavySplash) || bHeavySplash)
    {
        // High-velocity APFSDS / HEAT tank shell (~1400 m/s scaled for crisp readable RTS flight!)
        OutMuzzleSpeedUU = 9200.f;
        OutDragCoeff     = 0.000008f;
        OutGravityScale  = 0.85f;
    }
    else
    {
        // Small arms / autocannon / HMG tracer
        OutMuzzleSpeedUU = 11500.f;
        OutDragCoeff     = 0.000012f;
        OutGravityScale  = 0.35f;
    }
}

bool UWW3PhysicsSubsystem::SolveBallisticVelocity(
    const FVector& Start, const FVector& Target,
    float MuzzleSpeedUU, bool bHighArtilleryArc,
    FVector& OutLaunchVelocity, float& OutEstFlightTimeSec,
    float GravityScale) const
{
    const FVector Delta = Target - Start;
    if (GravityScale <= 0.01f)
    {
        const float Dist3D = FMath::Max(10.f, static_cast<float>(Delta.Size()));
        const float SpeedFlat = FMath::Max(200.f, MuzzleSpeedUU);
        OutLaunchVelocity = (Delta / Dist3D) * SpeedFlat;
        OutEstFlightTimeSec = FMath::Clamp(Dist3D / SpeedFlat, 0.06f, 12.0f);
        return true;
    }

    const FVector DeltaXY(Delta.X, Delta.Y, 0.f);
    const float DistXY = FMath::Max(10.f, static_cast<float>(DeltaXY.Size()));
    const float DZ = static_cast<float>(Delta.Z);
    const float G = FMath::Max(10.f, GravityUU * FMath::Max(0.05f, GravityScale));

    // Ensure muzzle speed is always sufficient to reach the target cleanly
    float Speed = FMath::Max(MuzzleSpeedUU, FMath::Sqrt(G * (DistXY + FMath::Abs(DZ))) * 1.18f);
    const float V2 = Speed * Speed;
    const float V4 = V2 * V2;
    const float Disc = V4 - G * (G * DistXY * DistXY + 2.f * DZ * V2);

    float PitchRad = 0.f;
    if (Disc >= 0.f)
    {
        const float Root = FMath::Sqrt(Disc);
        const float TanTheta = bHighArtilleryArc
            ? ((V2 + Root) / (G * DistXY))
            : ((V2 - Root) / (G * DistXY));
        PitchRad = FMath::Atan(TanTheta);
        if (bHighArtilleryArc)
        {
            // Keep artillery arcs dramatic & cinematic (32°..58°) without going straight vertical
            PitchRad = FMath::Clamp(PitchRad, FMath::DegreesToRadians(28.f), FMath::DegreesToRadians(58.f));
            // Recompute exact speed for clamped pitch angle so shell lands dead-on!
            const float CosP = FMath::Cos(PitchRad);
            const float Denom = 2.f * CosP * CosP * (DistXY * FMath::Tan(PitchRad) - DZ);
            if (Denom > 10.f)
            {
                Speed = FMath::Sqrt((G * DistXY * DistXY) / Denom);
            }
        }
    }
    else
    {
        PitchRad = FMath::DegreesToRadians(42.f);
        const float CosP = FMath::Cos(PitchRad);
        const float Denom = FMath::Max(10.f, 2.f * CosP * CosP * (DistXY * FMath::Tan(PitchRad) - DZ));
        Speed = FMath::Sqrt((G * DistXY * DistXY) / Denom);
    }

    const FVector DirXY = DeltaXY / DistXY;
    const float VHoriz = Speed * FMath::Cos(PitchRad);
    const float VVert  = Speed * FMath::Sin(PitchRad);
    OutLaunchVelocity = DirXY * VHoriz + FVector(0.f, 0.f, VVert);
    OutEstFlightTimeSec = FMath::Clamp(DistXY / FMath::Max(100.f, VHoriz), 0.06f, 6.5f);
    return true;
}

FWW3ArmorImpactResult UWW3PhysicsSubsystem::EvaluateArmorImpact(
    const FVector& IncomingDirNorm,
    const FVector& TargetFwd2D,
    const FVector& TargetRight2D,
    FName WeaponType,
    FName TargetArmorClass,
    bool bTargetIsVehicle,
    UWW3LockstepSubsystem* Lockstep)
{
    FWW3ArmorImpactResult R;
    R.ImpulseDir = IncomingDirNorm;
    if (!bTargetIsVehicle)
    {
        R.HitZone = TEXT("BODY");
        R.DamageMult = 1.f;
        return R;
    }

    // IncomingDirNorm points from attacker -> target; ToAttacker = -IncomingDirNorm
    const FVector ToAttacker2D = FVector(-IncomingDirNorm.X, -IncomingDirNorm.Y, 0.f).GetSafeNormal();
    const float DotFwd   = FVector::DotProduct(TargetFwd2D.GetSafeNormal2D(), ToAttacker2D);
    const float DotRight = FVector::DotProduct(TargetRight2D.GetSafeNormal2D(), ToAttacker2D);

    const bool bHeavyArmor = (TargetArmorClass == TEXT("heavy"));
    const EWW3ArmorArc Arc = WW3CombatRules::ClassifyArmorArcFromToAttackerDot(DotFwd);
    R.HitZone = WW3CombatRules::GetArmorArcHitZoneName(Arc);
    R.DamageMult = WW3CombatRules::GetArmorArcMultiplier(Arc, bHeavyArmor);

    FVector FaceNormal;
    if (Arc == EWW3ArmorArc::Front)
    {
        // Sloped front glacis (~38 deg upward slope on modern MBTs)
        FaceNormal = (TargetFwd2D.GetSafeNormal2D() * 0.78f + FVector(0.f, 0.f, 0.62f)).GetSafeNormal();
    }
    else if (Arc == EWW3ArmorArc::Rear)
    {
        // Vulnerable thin rear engine deck
        FaceNormal = (-TargetFwd2D.GetSafeNormal2D() * 0.94f + FVector(0.f, 0.f, 0.34f)).GetSafeNormal();
    }
    else
    {
        // Flank side hull
        const float SideSign = (DotRight >= 0.f) ? 1.f : -1.f;
        FaceNormal = (TargetRight2D.GetSafeNormal2D() * SideSign * 0.95f + FVector(0.f, 0.f, 0.31f)).GetSafeNormal();
    }

    // Incidence angle relative to surface normal (0 deg = perpendicular penetration, 90 deg = parallel graze)
    const float CosInc = FMath::Clamp(FVector::DotProduct(-IncomingDirNorm, FaceNormal), 0.05f, 1.0f);
    R.IncidenceDeg = FMath::RadiansToDegrees(FMath::Acos(CosInc));
    R.ReflectDir = (IncomingDirNorm - 2.f * FVector::DotProduct(IncomingDirNorm, FaceNormal) * FaceNormal).GetSafeNormal();

    // Deterministic glancing ricochet check for kinetic shells hitting heavy sloped frontal armor at oblique angle
    const bool bIsKinetic = (WeaponType == TEXT("tank") || WeaponType == TEXT("cannon") || WeaponType == TEXT("auto") || WeaponType == TEXT("gun") || WeaponType == TEXT("ap"));
    if (bIsKinetic && bHeavyArmor && Arc == EWW3ArmorArc::Front && R.IncidenceDeg > 58.f)
    {
        const float RicoChance = FMath::Clamp((R.IncidenceDeg - 58.f) / 36.f, 0.08f, 0.55f);
        float RicoRoll = 0.5f;
        if (Lockstep)
        {
            RicoRoll = Lockstep->NextRandFloat01();
        }
        else
        {
            // Safe deterministic fallback when called statically without a Lockstep pointer (zero FMath::FRand)
            uint64 H = UWW3LockstepSubsystem::FnvOffsetBasis;
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(FMath::RoundToInt(IncomingDirNorm.X * 10000.f)));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(FMath::RoundToInt(IncomingDirNorm.Y * 10000.f)));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(FMath::RoundToInt(TargetFwd2D.X * 10000.f)));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(FMath::RoundToInt(R.IncidenceDeg * 1000.f)));
            const uint32 Bits = static_cast<uint32>(H >> 40) & 0x00FFFFFFu;
            RicoRoll = static_cast<float>(Bits) / static_cast<float>(0x01000000u);
        }

        if (RicoRoll < RicoChance)
        {
            R.bRicochet = true;
            R.DamageMult = 0.12f; // Glancing deflection
        }
    }
    return R;
}

FWW3ArmorImpactResult UWW3PhysicsSubsystem::EvaluateArmorImpactDeterministic(
    const FVector& IncomingDirNorm,
    const FVector& TargetFwd2D,
    const FVector& TargetRight2D,
    FName WeaponType,
    FName TargetArmorClass,
    bool bTargetIsVehicle) const
{
    UWW3LockstepSubsystem* Lockstep = GetWorld() ? GetWorld()->GetSubsystem<UWW3LockstepSubsystem>() : nullptr;
    return EvaluateArmorImpact(IncomingDirNorm, TargetFwd2D, TargetRight2D, WeaponType, TargetArmorClass, bTargetIsVehicle, Lockstep);
}

void UWW3PhysicsSubsystem::ComputeBlastShockwave(
    const FVector& BlastCenter, const FVector& VictimPos,
    float BlastRadiusUU, float ExplosiveYieldKg, float VictimMassTons,
    FVector& OutLinearImpulseVel, float& OutPitchImpulseDeg, float& OutRollImpulseDeg)
{
    OutLinearImpulseVel = FVector::ZeroVector;
    OutPitchImpulseDeg = 0.f;
    OutRollImpulseDeg  = 0.f;

    const FVector Delta = VictimPos - BlastCenter;
    const float Dist = FMath::Max(60.f, Delta.Size2D());
    if (Dist > BlastRadiusUU) return;

    // Realistic inverse-square overpressure decay smoothed near core
    const float NormD = Dist / FMath::Max(100.f, BlastRadiusUU);
    const float Atten = FMath::Square(1.f - NormD);
    const float MassK = 10.f / FMath::Max(1.5f, VictimMassTons);
    const float Mag = FMath::Clamp(ExplosiveYieldKg * 22.f * Atten * MassK, 0.f, 650.f);

    const FVector Dir = (Delta.GetSafeNormal2D() + FVector(0.f, 0.f, 0.42f)).GetSafeNormal();
    OutLinearImpulseVel = Dir * Mag;
    OutPitchImpulseDeg  = FMath::Clamp(Atten * ExplosiveYieldKg * 0.55f * MassK, 0.f, 16.f);
    OutRollImpulseDeg   = FMath::Clamp(Atten * ExplosiveYieldKg * 0.65f * MassK, 0.f, 18.f);
}

bool UWW3PhysicsSubsystem::Sample4PointTerrainPlane(
    const FVector& CenterPos, const FVector& Forward2D, const FVector& Right2D,
    float HalfLengthUU, float HalfWidthUU, const AActor* IgnoreActor,
    float& OutAvgGroundZ, float& OutSlopePitchDeg, float& OutSlopeRollDeg) const
{
    UWorld* World = GetWorld();
    if (!World) return false;

    const FVector F = Forward2D.GetSafeNormal2D();
    const FVector R = Right2D.GetSafeNormal2D();
    const FVector Offsets[4] = {
         F * HalfLengthUU - R * HalfWidthUU, // Front-Left
         F * HalfLengthUU + R * HalfWidthUU, // Front-Right
        -F * HalfLengthUU - R * HalfWidthUU, // Rear-Left
        -F * HalfLengthUU + R * HalfWidthUU  // Rear-Right
    };

    FCollisionQueryParams QP(SCENE_QUERY_STAT(WW3Susp4Pt), false);
    if (IgnoreActor) QP.AddIgnoredActor(IgnoreActor);

    // Strictly trace against Terrain StaticMeshComponent ONLY (never building roofs, trees, or other units!)
    UStaticMeshComponent* TerrainSMC = nullptr;
    for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
    {
        UStaticMeshComponent* SMC = It->GetStaticMeshComponent();
        if (!SMC || !SMC->GetStaticMesh()) continue;
        const FString AName = It->GetName();
        const FString MName = SMC->GetStaticMesh()->GetName();
        const FString Mat0Name = SMC->GetMaterial(0) ? SMC->GetMaterial(0)->GetName() : FString();
        if (AName.Contains(TEXT("Battlefield_Ground")) || MName.Contains(TEXT("SM_WW3_Terrain_"))
            || MName.Contains(TEXT("SM_WW3_Theater_")) || MName.Contains(TEXT("SM_WW3_StraitsOfThunder_Terrain"))
            || Mat0Name.Contains(TEXT("M_WW3_CoH3_Terrain")))
        {
            TerrainSMC = SMC;
            break;
        }
    }
    if (!TerrainSMC) return false;

    float Zs[4] = { CenterPos.Z, CenterPos.Z, CenterPos.Z, CenterPos.Z };
    bool bValid[4] = { false, false, false, false };
    float ValidSum = 0.f;
    int32 Hits = 0;
    for (int32 i = 0; i < 4; ++i)
    {
        const FVector P = CenterPos + Offsets[i];
        FHitResult H;
        if (TerrainSMC->LineTraceComponent(H, FVector(P.X, P.Y, CenterPos.Z + 1200.f), FVector(P.X, P.Y, CenterPos.Z - 1200.f), QP))
        {
            // Sanitize outlier steps so a steep cliff drop never pitches or flips a tank
            if (FMath::Abs(H.ImpactPoint.Z - CenterPos.Z) <= 110.f)
            {
                Zs[i] = H.ImpactPoint.Z;
                bValid[i] = true;
                ValidSum += Zs[i];
                ++Hits;
            }
        }
    }
    if (Hits == 0) return false;

    const float ValidAvg = ValidSum / static_cast<float>(Hits);
    for (int32 i = 0; i < 4; ++i)
    {
        if (!bValid[i])
        {
            Zs[i] = ValidAvg;
        }
    }

    const float FrontZ = 0.5f * (Zs[0] + Zs[1]);
    const float RearZ  = 0.5f * (Zs[2] + Zs[3]);
    const float LeftZ  = 0.5f * (Zs[0] + Zs[2]);
    const float RightZ = 0.5f * (Zs[1] + Zs[3]);

    OutAvgGroundZ = 0.25f * (Zs[0] + Zs[1] + Zs[2] + Zs[3]);
    OutSlopePitchDeg = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(FrontZ - RearZ, FMath::Max(60.f, HalfLengthUU * 2.f))), -16.f, 16.f);
    OutSlopeRollDeg  = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(LeftZ - RightZ, FMath::Max(40.f, HalfWidthUU * 2.f))), -14.f, 14.f);
    return true;
}

void UWW3PhysicsSubsystem::StepSuspension(
    FWW3SuspensionState& State, const FWW3VehiclePhysicsParams& Params,
    float ForwardAccelUU, float YawRateDegSec, float SpeedUU, float Dt,
    float MaxSpeedUU, bool bOnBridge)
{
    const float ClampedDt = FMath::Clamp(Dt, 0.001f, 0.05f);

    // Dynamic squat/dive from longitudinal acceleration & outward body roll from centrifugal turn force:
    // +ForwardAccelUU -> weight shifts rearward -> nose lifts UP (+Pitch); braking -> nose dives DOWN (-Pitch).
    // +YawRateDegSec (right turn) -> centrifugal force rolls body outward to the LEFT (-Roll).
    const float BrakeBoost = (ForwardAccelUU < -60.f) ? 1.38f : 1.0f;
    const float SquatPitch = FMath::Clamp(ForwardAccelUU * Params.AccelSquatGain * BrakeBoost, -9.5f, 8.5f);
    const float CentrifugalRoll = FMath::Clamp(-YawRateDegSec * (SpeedUU * 0.0028f) * Params.TurnRollGain, -12.f, 12.f);

    // Physically-damped multi-frequency terrain roughness chatter scaled by ForwardSpeed01,
    // attenuated by 75% on smooth paved bridge decks (bOnBridge or GroundZ near bridge deck Z=16 UU)
    const float ForwardSpeed01 = FMath::Clamp(SpeedUU / FMath::Max(120.f, MaxSpeedUU), 0.f, 1.f);
    const bool bSmoothDeck = bOnBridge || State.bOnBridge || (FMath::Abs(State.GroundZ - 16.f) < 6.f);
    const float SurfaceRoughness = bSmoothDeck ? 0.25f : 1.0f;

    State.RoughnessPhase += ClampedDt * (SpeedUU * 0.024f);
    if (State.RoughnessPhase > 6283.185f)
    {
        State.RoughnessPhase = FMath::Fmod(State.RoughnessPhase, 6283.185f);
    }

    const float Ph = State.RoughnessPhase;
    const float WaveP = 0.62f * FMath::Sin(Ph) + 0.38f * FMath::Sin(Ph * 1.73f + 1.1f);
    const float WaveR = 0.58f * FMath::Cos(Ph * 1.19f + 0.5f) + 0.42f * FMath::Sin(Ph * 2.37f + 2.3f);
    const float WaveH = 0.60f * FMath::Sin(Ph * 1.47f + 0.8f) + 0.40f * FMath::Cos(Ph * 2.61f + 1.7f);

    const float ChatterScale = ForwardSpeed01 * SurfaceRoughness;
    const float BumpPitch = WaveP * 0.85f * ChatterScale;
    const float BumpRoll  = WaveR * 1.15f * ChatterScale;
    const float BumpHeave = WaveH * 2.20f * ChatterScale;

    const float WantPitch = State.TargetPitch + SquatPitch + BumpPitch;
    const float WantRoll  = State.TargetRoll  + CentrifugalRoll + BumpRoll;
    const float WantHeave = BumpHeave;

    // Second-order damped spring integration (explicit semi-implicit Euler — unconditionally stable at 60Hz!)
    const float PitchAcc = -Params.SuspensionK * (State.PitchDeg - WantPitch) - Params.SuspensionC * State.PitchVel;
    State.PitchVel += PitchAcc * ClampedDt;
    State.PitchDeg = FMath::Clamp(State.PitchDeg + State.PitchVel * ClampedDt, -16.f, 16.f);

    const float RollAcc = -Params.SuspensionK * (State.RollDeg - WantRoll) - Params.SuspensionC * State.RollVel;
    State.RollVel += RollAcc * ClampedDt;
    State.RollDeg = FMath::Clamp(State.RollDeg + State.RollVel * ClampedDt, -14.f, 14.f);

    const float HeaveAcc = -(Params.SuspensionK * 1.4f) * (State.HeaveUU - WantHeave) - (Params.SuspensionC * 1.2f) * State.HeaveVel;
    State.HeaveVel += HeaveAcc * ClampedDt;
    State.HeaveUU = FMath::Clamp(State.HeaveUU + State.HeaveVel * ClampedDt, -28.f, 28.f);
}
