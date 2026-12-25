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
 *  - Bright incandescent fireball core + dynamic muzzle/blast point light flash
 *  - Expanding, rising dark soot/dust smoke plume using soft Fresnel-faded M_WW3_CoH3_FX. */
UCLASS()
class WW3_API AWW3FXActor : public AActor
{
    GENERATED_BODY()
public:
    AWW3FXActor();
    virtual void Tick(float DeltaSeconds) override;
    void Init(UStaticMesh* Mesh, UMaterialInterface* FXMat, const FLinearColor& Color, float SizeUU, float Life, bool bIsSmokeOnly = false);

    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FlashCore;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> SmokePlume;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> BlastLight;

private:
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CoreMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SmokeMID;
    float Age = 0.f;
    float Lifetime = 0.8f;
    float Size = 120.f;
    bool bSmokeOnly = false;
    FLinearColor CoreColor = FLinearColor(1.f, 0.55f, 0.14f, 1.f);
    FVector DriftVel = FVector::ZeroVector;
};

/** RTS camera rig: CoH3 top-down tactical pitch curve, free 360-degree yaw, spring-arm zoom. */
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
