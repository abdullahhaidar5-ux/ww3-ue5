#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "WW3FX.generated.h"

class UStaticMeshComponent;
class UPointLightComponent;
class USpringArmComponent;
class UCameraComponent;
class UMaterialInstanceDynamic;
class AWW3GameMode;

enum class EWW3FXStyle : uint8
{
    StandardBlast = 0,
    AmmoRackCookOff = 1,
    MachShockwave = 2,
    ContrailPuff = 3,
    WeatherMote = 4
};

/** CoH3 Multi-Stage Combat VFX:
 *  - Stage 1: Incandescent blast fireball core + cinematic warm dynamic illumination flash
 *  - Stage 2: Crisp ground-hugging expanding shockwave / ember halo ring (or Mach condensation ring)
 *  - Stage 3: Rising, asymmetric billowing soot/dust smoke plumes with wind drift, biome tinting & color evolution
 *  - Cycle 2: Dedicated Ammo-Rack Cook-Off vertical fire jet + 6.5s black oil plume & biome-reactive dust puffs. */
UCLASS()
class WW3_API AWW3FXActor : public AActor
{
    GENERATED_BODY()
public:
    AWW3FXActor();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    void Init(UStaticMesh* Mesh, UStaticMesh* PlaneMesh, UMaterialInterface* FXMat, UMaterialInterface* RingMat,
              const FLinearColor& Color, float SizeUU, float Life, bool bIsSmokeOnly = false, bool bIsDustPuff = false,
              AWW3GameMode* InOwnerGM = nullptr, EWW3FXStyle InStyle = EWW3FXStyle::StandardBlast);

    /** Lightweight biome-reactive dust/snow/sand puff spawner for moving ground vehicles. */
    static AWW3FXActor* SpawnDustPuff(UWorld* World, const FVector& Loc, const FLinearColor& BiomeTint, float Scale = 1.0f, float Life = 0.85f);

    /** Catastrophic tank/armored ammo-rack vertical fire jet + 6.5s rising billowing black oil wreck smoke plume. */
    static AWW3FXActor* SpawnAmmoRackCookOff(UWorld* World, const FVector& Loc, float Scale = 1.0f);

    /** Expanding supersonic Mach condensation shockwave pressure ring + towering black smoke column on Cruise/Ballistic impact. */
    static AWW3FXActor* SpawnMachShockwave(UWorld* World, const FVector& Loc, float RadiusUU = 720.f);

    /** Lightweight atmospheric weather mote spawner (snow flurry, desert sand wisp, or rain streak; capped & disabled in headless/NullRHI). */
    static AWW3FXActor* SpawnWeatherMote(UWorld* World, const FVector& Loc, const FLinearColor& Tint, const FVector& WindDriftVel, float SizeUU = 36.f, float Life = 1.6f);

    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FlashCore;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> SmokePlume;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> SecondarySmoke;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> ShockRing;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> BlastLight;

private:
    TWeakObjectPtr<AWW3GameMode> OwnerGM;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CoreMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SmokeMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RingMID;
    EWW3FXStyle FXStyle = EWW3FXStyle::StandardBlast;
    float Age = 0.f;
    float Lifetime = 0.8f;
    float Size = 120.f;
    float PeakLightIntensity = 0.f;
    FVector GroundNormal = FVector::UpVector;
    bool bSmokeOnly = false;
    bool bDustPuff = false;
    FLinearColor CoreColor = FLinearColor(1.f, 0.55f, 0.14f, 1.f);
    FVector DriftVel = FVector::ZeroVector;
    FVector SecDriftVel = FVector::ZeroVector;
    FVector CoreAsym = FVector(1.f, 1.f, 1.f);
    FVector SmokeAsym = FVector(1.f, 1.f, 1.f);
    FVector SecAsym = FVector(1.f, 1.f, 1.f);
    FRotator SmokeSpin = FRotator::ZeroRotator;
    FRotator SecSpin = FRotator::ZeroRotator;
};

/** RTS camera rig: CoH3 top-down tactical pitch curve, free 360-degree yaw, spring-arm zoom & subtle combat shake. */
UCLASS()
class WW3_API AWW3CameraPawn : public APawn
{
    GENERATED_BODY()
public:
    AWW3CameraPawn();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<USceneComponent> Root;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<USpringArmComponent> Arm;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UCameraComponent> Camera;
};
