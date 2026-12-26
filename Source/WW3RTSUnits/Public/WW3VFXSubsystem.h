#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3VFXSubsystem.generated.h"

class UNiagaraSystem;
class UNiagaraComponent;
class USceneComponent;
class UMaterialInterface;
struct FWW3MassCombatEvent;

/**
 * Native GPU/CPU Niagara Battlefield VFX Subsystem (Wave 4 — North Star #2, P0-VIS-03, P1-SIM-02).
 * Replaces sphere-balloon AWW3FXActor spawns and 18 Actors/frame Mass combat churn with preloaded,
 * throttled UNiagaraSystem assets under /Game/VFX/NS_WW3_*.
 */
UCLASS()
class WW3RTSUNITS_API UWW3VFXSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Preloads all 7 /Game/VFX/NS_WW3_* Niagara systems into GC-rooted UPROPERTY pointers. Returns loaded count. */
    int32 PreloadNiagaraSystems();
    int32 GetLoadedSystemCount() const { return LoadedSystemCount; }
    bool HasExplosionNiagara() const { return NS_ArtilleryBlast != nullptr || NS_SmallExplosion != nullptr; }

    /** Spawns a realistic blackbody SubUV explosion + smoke + sparks burst. Returns true if handled by Niagara. */
    bool SpawnExplosion(const FVector& WorldLoc, float Scale = 1.f, bool bHeavyArtillery = false);

    /** Spawns directional muzzle flash & gunsmoke burst. */
    bool SpawnMuzzleFlash(const FVector& WorldLoc, const FVector& ForwardDir, float Scale = 1.f);

    /** Spawns sleek ballistic tracer burst (non-cartoony, throttled). */
    bool SpawnTracer(const FVector& StartLoc, const FVector& EndLoc, float Scale = 1.f);

    /** Attaches persistent rocket motor exhaust & smoke ribbon trail to a flying missile/shell component. */
    UNiagaraComponent* AttachRocketTrail(USceneComponent* AttachParent, float Scale = 1.f);

    /** Spawns lingering black smoke & fire column on a destroyed armored wreck. */
    bool SpawnWreckFireSmoke(const FVector& WorldLoc, float Scale = 1.f);

    /** Spawns subtle ground dust / diesel exhaust puff. */
    bool SpawnVehicleDust(const FVector& WorldLoc, float Scale = 1.f);

    /** Consumes batched Mass ECS combat events directly into Niagara (zero per-event SpawnActor!). */
    void ConsumeMassCombatEvents(const TArray<FWW3MassCombatEvent>& Events);

private:
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_ArtilleryBlast;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_SmallExplosion;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_RocketTrailRibbon;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_BallisticTracer;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_MuzzleFlash;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_WreckFireSmoke;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_VehicleDust;

    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> MatFireball;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> MatSmoke;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> MatDust;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> MatTracer;

    int32 LoadedSystemCount = 0;
    uint32 LastFrameCounter = 0;
    int32 SpawnsThisFrame = 0;
    static constexpr int32 MaxNiagaraSpawnsPerFrame = 28;

    bool TryConsumeBudget();
};
