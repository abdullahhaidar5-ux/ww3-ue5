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

/** CoH3 Multi-Stage Combat VFX:
 *  - Stage 1: Incandescent blast fireball core + dynamic illumination flash
 *  - Stage 2: Expanding shockwave / ember halo ring
 *  - Stage 3: Rising, billowing soot/dust smoke plume with wind drift. */
UCLASS()
class WW3_API AWW3FXActor : public AActor
{
    GENERATED_BODY()
public:
    AWW3FXActor();
    virtual void Tick(float DeltaSeconds) override;
    void Init(UStaticMesh* Mesh, UStaticMesh* PlaneMesh, UMaterialInterface* FXMat, UMaterialInterface* RingMat,
              const FLinearColor& Color, float SizeUU, float Life, bool bIsSmokeOnly = false, bool bIsDustPuff = false);

    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FlashCore;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> SmokePlume;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> SecondarySmoke;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> ShockRing;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> BlastLight;

private:
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CoreMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SmokeMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RingMID;
    float Age = 0.f;
    float Lifetime = 0.8f;
    float Size = 120.f;
    bool bSmokeOnly = false;
    bool bDustPuff = false;
    FLinearColor CoreColor = FLinearColor(1.f, 0.55f, 0.14f, 1.f);
    FVector DriftVel = FVector::ZeroVector;
    FVector SecDriftVel = FVector::ZeroVector;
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
