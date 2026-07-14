// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PharaonCannonball.generated.h"

class UBox3DBodyComponent;
class UBox3DSphereShapeComponent;
class UNiagaraSystem;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Round shot from the Monte Cristo's broadside — a dense Box3D sphere flown as
 * a bullet body (continuous collision) so it cannot tunnel through a skiff
 * hull at muzzle speed.
 *
 * The round carries NO scripted damage: the hit is the solver resolving ~100 kg
 * of iron at 60 m/s, and the TARGET decides what that momentum means (an
 * APharaonAttackBoat shatters into floating debris when the incoming momentum
 * beats its ShatterMomentumThreshold — see GetMomentum()).
 *
 * Iron sinks: there is deliberately no buoyancy component. A spent round
 * despawns once it settles DespawnDepthBelowWater under the waterline, or
 * after MaxLifetimeSeconds as a backstop, so long fights don't accumulate
 * bodies.
 *
 * Visual: SM_Pirate_Cannon_Ball_00 from the showcase art pack when present,
 * fitted to the collision radius; an engine sphere otherwise (CI-safe).
 *
 * Spawners (APharaonShipPawn::FireBroadside, tests) configure Radius/Density
 * and the body's InitialLinearVelocity between SpawnActorDeferred and
 * FinishSpawning.
 */
UCLASS()
class BOX3DDEMOS_API APharaonCannonball : public AActor
{
	GENERATED_BODY()

public:
	APharaonCannonball();

	virtual void Tick(float DeltaSeconds) override;
	virtual void OnConstruction(const FTransform& Transform) override;

	// --- Components ----------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBodyComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DSphereShapeComponent> Shot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> ShotMesh;

	// --- Shot tuning ---------------------------------------------------------

	/** Shot radius, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot", meta = (ClampMin = "1"))
	float Radius = 15.0f;

	/** Iron density, kg/m^3 (~99 kg at the default radius). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot", meta = (ClampMin = "0"))
	float Density = 7000.0f;

	/** Round-shot visual; fitted to Radius when the art pack is present. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot")
	TSoftObjectPtr<UStaticMesh> ShotMeshOverride;

	/** Rendered-size multiplier on the shot mesh ONLY (physics radius is always
	 *  exact). A true-scale 15 cm ball is invisible at combat ranges, which plays
	 *  as "the cannons never fired"; 1.75x keeps the shot readable in flight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot", meta = (ClampMin = "1"))
	float VisualScale = 1.75f;

	/** Waterline for the sink-despawn check, world Z (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot")
	float WaterLevelZ = 0.0f;

	/** Optional C++ surface query supplied by the firing ship. It mirrors the
	 *  ship/debris pull model so splash detection uses the same Gerstner surface
	 *  and deterministic simulation clock as buoyancy. WaterLevelZ is the fallback. */
	TFunction<double(const FVector& WorldLocation, float SimTimeSeconds)> WaterSurfaceProvider;

	/** Showcase-only one-shot ripple actor spawned when the round crosses the
	 *  water surface downward. Null-safe: HostProject/CI has no pack and spawns
	 *  nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot|Splash")
	TSoftClassPtr<AActor> SplashActorClass;

	/** Backstop lifetime for a spawned ripple actor, seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot|Splash", meta = (ClampMin = "0.1"))
	float SplashLifeSeconds = 3.0f;

	/** Showcase-only one-shot explosion burst at the strike point when the round
	 *  makes an ACCEPTED structural hull impact (a claimed hit — sail/deck taps and
	 *  water crossings do not fire it; the splash ripple already covers water).
	 *  Null-safe and pack-gated exactly like SplashActorClass: HostProject/CI has
	 *  no NiagaraExamples pack, so it resolves to null and spawns nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot|Impact")
	TSoftObjectPtr<UNiagaraSystem> ImpactExplosionFX;

	/** Uniform scale applied to the spawned explosion system. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot|Impact", meta = (ClampMin = "0.1"))
	float ImpactExplosionScale = 1.0f;

	/** Depth below the waterline at which a sunk round despawns, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot", meta = (ClampMin = "0"))
	float DespawnDepthBelowWater = 1500.0f;

	/** Hard lifetime backstop, seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shot", meta = (ClampMin = "0"))
	float MaxLifetimeSeconds = 20.0f;

	// --- API -----------------------------------------------------------------

	/** |p| = mass * speed the round carries right now, kg*cm/s. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Shot")
	float GetMomentum() const;

	/** |p| the round carried INTO the current physics step, kg*cm/s — cached on
	 *  the subsystem's pre-step hook. Contact events are polled AFTER the step,
	 *  by which time the solver has already bled the round's speed into the
	 *  collision; a target judging a hit (the skiff's shatter threshold) must
	 *  read this, not the post-impact GetMomentum(). */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Shot")
	float GetImpactMomentum() const { return MomentumIntoStep; }

	/** Shot mass from Radius/Density, kg. Valid before the body exists — the
	 *  ship uses it to book recoil at fire time. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Shot")
	float ComputeMassKg() const;

	/** Claim this round's one accepted structural impact. Sail/deck
	 *  classification and harmless taps do not claim it. */
	bool TryClaimStructuralImpact();

	/** Retire a structurally spent round at the current step's post-event boundary.
	 *  The actor remains valid through the complete hit/sensor event batch, then its
	 *  Box3D body is removed before a catch-up fixed step can simulate it again. */
	void RetireAfterStructuralImpact();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void ApplyShotSetup();
	void HandlePreStep(class UBox3DWorldSubsystem& InSubsystem, int64 StepIndex);
	void HandleStructuralRetirement(class UBox3DWorldSubsystem& InSubsystem, int64 StepIndex);
	void UnbindStructuralRetirement();
	double GetCurrentWaterSurfaceZ() const;
	void SpawnWaterSplash(double SurfaceZ);
	void SpawnImpactExplosion();

	FDelegateHandle PreStepHandle;
	FDelegateHandle StructuralRetirementHandle;

	UPROPERTY(Transient)
	TObjectPtr<UClass> ResolvedSplashClass;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> ResolvedImpactFX;

	float MomentumIntoStep = 0.0f;
	float LifeSeconds = 0.0f;
	bool bWasAboveWater = true;
	bool bSplashSpawned = false;
	bool bStructuralImpactClaimed = false;
	bool bStructuralRetirementScheduled = false;
};
