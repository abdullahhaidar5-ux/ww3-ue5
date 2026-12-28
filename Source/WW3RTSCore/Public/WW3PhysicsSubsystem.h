#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3PhysicsSubsystem.generated.h"

class UWW3LockstepSubsystem;

USTRUCT(BlueprintType)
struct FWW3VehiclePhysicsParams
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MassTons            = 48.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MaxAccelUU          = 340.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MaxBrakeUU          = 620.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float TurnRateDegSec      = 95.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float LateralGrip         = 6.5f;   // Tire/track traction vs drift
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool  bTrackedNeutralTurn = true;   // Tanks pivot in place; wheeled need forward motion
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float SuspensionK         = 34.f;   // Spring stiffness (rad/s)^2
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float SuspensionC         = 6.8f;   // Viscous damping
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float AccelSquatGain      = 0.009f; // Pitch back under throttle
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float TurnRollGain        = 0.055f; // Body roll in turns
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float CannonRecoilPitch   = 6.5f;   // Pitch impulse on main gun fire
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float HalfLengthUU        = 280.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float HalfWidthUU         = 145.f;
};

struct FWW3SuspensionState
{
    float PitchDeg       = 0.f;
    float PitchVel       = 0.f;
    float RollDeg        = 0.f;
    float RollVel        = 0.f;
    float HeaveUU        = 0.f;
    float HeaveVel       = 0.f;
    float GroundZ        = 0.f;
    float TargetPitch    = 0.f;
    float TargetRoll     = 0.f;
    float RoughnessPhase = 0.f;
    bool  bOnBridge      = false;
};

struct FWW3ArmorImpactResult
{
    bool  bRicochet       = false;
    float DamageMult      = 1.f;
    float IncidenceDeg    = 0.f;
    FName HitZone         = TEXT("FRONT");
    FVector ReflectDir    = FVector::UpVector;
    FVector ImpulseDir    = FVector::ZeroVector;
};

/** Hyper-Realistic Military Physics Subsystem:
 *  - Newtonian ballistic trajectory solver (gravity, quadratic drag, weather wind)
 *  - Sloped armor terminal ballistics (penetration, directional zones, glancing AP ricochets)
 *  - Inverse-square explosive overpressure shockwave impulse
 *  - 4-point raycast terrain sampling & second-order spring-damper vehicle suspension dynamics. */
UCLASS()
class WW3RTSCORE_API UWW3PhysicsSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr float GravityUU = 980.f; // 9.8 m/s^2 in Unreal cm/s^2

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;

    /** Current battlefield wind vector in UU/s (driven by weather: clear, rain, sandstorm, storm). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Physics")
    FVector WindVelocityUU = FVector(120.f, 45.f, 0.f);

    void SetWeatherWind(FName WeatherKey);

    /** Returns realistic mass/suspension/traction parameters for a vehicle class & HP. */
    static FWW3VehiclePhysicsParams GetVehiclePhysicsParams(FName UnitCls, FName ArmorClass, float VisualRadiusUU);

    /** Solves Newtonian ballistic launch velocity from Start to Target under gravity (-980 cm/s^2 * GravityScale). */
    bool SolveBallisticVelocity(
        const FVector& Start,
        const FVector& Target,
        float MuzzleSpeedUU,
        bool bHighArtilleryArc,
        FVector& OutLaunchVelocity,
        float& OutEstFlightTimeSec,
        float GravityScale = 1.0f) const;

    /** Returns realistic muzzle velocity (UU/s), drag coefficient, and gravity scale by weapon type. */
    static void GetWeaponBallisticProfile(FName WeaponType, bool bHeavySplash, float& OutMuzzleSpeedUU, float& OutDragCoeff, float& OutGravityScale, bool& bOutHighArc);

    /** Evaluates sloped-armor penetration & glancing ricochet physics against target orientation.
     *  Uses canonical WW3CombatRules directional armor arcs & deterministic Lockstep RNG (never FMath::FRand). */
    static FWW3ArmorImpactResult EvaluateArmorImpact(
        const FVector& IncomingDirNorm,
        const FVector& TargetFwd2D,
        const FVector& TargetRight2D,
        FName WeaponType,
        FName TargetArmorClass,
        bool bTargetIsVehicle,
        UWW3LockstepSubsystem* Lockstep = nullptr);

    /** World-bound deterministic armor evaluation that automatically resolves UWW3LockstepSubsystem. */
    FWW3ArmorImpactResult EvaluateArmorImpactDeterministic(
        const FVector& IncomingDirNorm,
        const FVector& TargetFwd2D,
        const FVector& TargetRight2D,
        FName WeaponType,
        FName TargetArmorClass,
        bool bTargetIsVehicle) const;

    /** Computes physically realistic inverse-square blast impulse (UU/s delta-V & suspension torque). */
    static void ComputeBlastShockwave(
        const FVector& BlastCenter,
        const FVector& VictimPos,
        float BlastRadiusUU,
        float ExplosiveYieldKg,
        float VictimMassTons,
        FVector& OutLinearImpulseVel,
        float& OutPitchImpulseDeg,
        float& OutRollImpulseDeg);

    /** 4-point raycast ground contact solver for authentic tank/truck slope conformance & suspension. */
    bool Sample4PointTerrainPlane(
        const FVector& CenterPos,
        const FVector& Forward2D,
        const FVector& Right2D,
        float HalfLengthUU,
        float HalfWidthUU,
        const AActor* IgnoreActor,
        float& OutAvgGroundZ,
        float& OutSlopePitchDeg,
        float& OutSlopeRollDeg) const;

    /** Steps second-order spring-damper suspension (squat, dive, roll, terrain chatter, cannon recoil, blast rock). */
    static void StepSuspension(
        FWW3SuspensionState& State,
        const FWW3VehiclePhysicsParams& Params,
        float ForwardAccelUU,
        float YawRateDegSec,
        float SpeedUU,
        float Dt,
        float MaxSpeedUU = 450.f,
        bool bOnBridge = false);
};
