#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "WW3FX.generated.h"

class UStaticMeshComponent;
class USpringArmComponent;
class UCameraComponent;

/** Short-lived blast/impact puff (expands then collapses). */
UCLASS()
class WW3_API AWW3FXActor : public AActor
{
    GENERATED_BODY()
public:
    AWW3FXActor();
    virtual void Tick(float DeltaSeconds) override;
    void Init(UStaticMesh* Mesh, UMaterialInterface* BaseMat, const FLinearColor& Color, float SizeUU, float Life);

    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Puff;
private:
    float Age = 0.f;
    float Lifetime = 0.6f;
    float Size = 100.f;
};

/** RTS camera rig: free 360-degree yaw, pitch, spring-arm zoom. Driven by AWW3PlayerController. */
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
