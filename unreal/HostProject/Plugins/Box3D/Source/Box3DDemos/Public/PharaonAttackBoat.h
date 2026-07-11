// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PharaonAttackBoat.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UBox3DBodyComponent;
class UBox3DBoxShapeComponent;
class UBox3DBuoyancyComponent;
class UBox3DWorldSubsystem;

/**
 * "Operation Pharaon" hostile fast-attack skiff — a small, light, buoyant Box3D
 * body that runs a suicide seek on the Monte Cristo and detonates on the hull.
 * Everything is emergent rigid-body motion: propeller thrust along the hull's
 * own forward axis plus a speed-scaled rudder that yaws it toward the target
 * (the ship's rudder pattern, tuned aggressive), all riding on a Box3D buoyancy
 * component so it planes across the surface.
 *
 * Contact with the target ship (OnBox3DContactBegin filtered to TargetShip)
 * arms a blast: a directed AddImpulseAtLocation on the ship at the ram point
 * (rocking the hull) plus a linearly-falling-off radial AddImpulse to every
 * Box3D body within BlastRadius (scattering deck cargo), then the skiff is
 * destroyed and the ship books HullDamage from the impulse it absorbed. The
 * blast is DEFERRED one step so it fires from UpdateSeek (outside the physics
 * step), never from inside contact dispatch.
 *
 * "Kills" are kinetic, not scripted: a gun round that flips the skiff (up.Z <
 * CapsizeUpThreshold sustained for CapsizeSustainSeconds) leaves it dead in the
 * water — seek and blast both go inert. There are no health bars.
 *
 * Testability: UpdateSeek() is the fixed-step entry point; automation calls it
 * directly alongside the subsystem tick.
 */
UCLASS()
class BOX3DDEMOS_API APharaonAttackBoat : public AActor
{
	GENERATED_BODY()

public:
	APharaonAttackBoat();

	virtual void Tick(float DeltaSeconds) override;

	// --- Components ----------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBodyComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Hull;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> HullMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBuoyancyComponent> Buoyancy;

	// --- Target + water ------------------------------------------------------

	/** The vessel to ram (the Monte Cristo = the player ship). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Target")
	TObjectPtr<AActor> TargetShip;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Water")
	float WaterLevelZ = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Water", meta = (ClampMin = "0"))
	float FluidDensity = 1000.0f;

	// --- Hull geometry -------------------------------------------------------

	/** Skiff half-extents (cm) ~ 3.0 x 1.1 x 0.9 m. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector HullHalfExtent = FVector(150.0, 55.0, 45.0);

	/** Skiff density (kg/m^3). ~300 => rides high and light. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull", meta = (ClampMin = "0"))
	float HullDensity = 300.0f;

	/** Skiff visual (SM_Wooden_Boat_02 from the art pack when present), fitted
	 *  to the hull box; the placeholder cube otherwise (CI-safe). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	TSoftObjectPtr<UStaticMesh> BoatMeshOverride;

	/** Rotation fitting the boat art onto the X-forward hull (the pack's hulls
	 *  are Y-along-length, like the galleon — tune here if the art disagrees). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FRotator BoatMeshRelativeRotation = FRotator(0.0, 90.0, 0.0);

	// --- Seek ----------------------------------------------------------------

	/** Propeller thrust per metre of range to the target, N/m (thrust scales with
	 *  distance so it charges hard from far out). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Seek", meta = (ClampMin = "0"))
	float SeekForcePerMetre = 3000.0f;

	/** Hard cap on propeller thrust, N. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Seek", meta = (ClampMin = "0"))
	float SeekMaxForce = 80000.0f;

	/** Rudder yaw torque per unit heading error, scaled by mass and speed.
	 *  Aggressive so the skiff jinks onto the target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Seek", meta = (ClampMin = "0"))
	float SeekYawGain = 60000.0f;

	/** Forward speed (cm/s) at which the rudder reaches full authority. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Seek", meta = (ClampMin = "1"))
	float RudderFullSpeedCmS = 200.0f;

	/** Minimum rudder authority even near rest [0..1] — a nimble skiff still
	 *  claws its bow around at low way. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Seek", meta = (ClampMin = "0", ClampMax = "1"))
	float MinRudderAuthority = 0.35f;

	// --- Blast ---------------------------------------------------------------

	/** Directed impulse dumped into the ship at the ram point, kg*cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Blast", meta = (ClampMin = "0"))
	float BlastImpulse = 3.0e6f;

	/** Peak radial impulse on nearby bodies at the blast centre, kg*cm/s (falls
	 *  off linearly to 0 at BlastRadius). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Blast", meta = (ClampMin = "0"))
	float BlastRadialImpulse = 120000.0f;

	/** Radius of the radial scatter, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Blast", meta = (ClampMin = "0"))
	float BlastRadius = 900.0f;

	/** Hole area (cm^2) the ram blast tears in the ship's hull at the strike
	 *  point, fed to the ship's flooding model. A charge below the waterline is
	 *  what actually starts her flooding — a ram is a big, jagged hole. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Blast", meta = (ClampMin = "0"))
	float BlastBreachAreaCm2 = 1200.0f;

	// --- Shatter (cannonball kill) --------------------------------------------

	/** Incoming round momentum (kg*cm/s = ball mass * speed) past which a hit
	 *  tears the skiff apart. ~99 kg of iron needs >= ~30 m/s of remaining way —
	 *  a spent, bobbing round just shoves the hull around. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shatter", meta = (ClampMin = "0"))
	float ShatterMomentumThreshold = 3.0e5f;

	/** Timber planks thrown by the shatter (each a floating Box3D body). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shatter", meta = (ClampMin = "0"))
	int32 DebrisPlankCount = 6;

	/** Plank half-extents, cm (~2.2 m ship's timber). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shatter")
	FVector DebrisPlankHalfExtent = FVector(110.0, 14.0, 7.0);

	/** Plank density, kg/m^3 — dry timber, floats half-proud. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shatter", meta = (ClampMin = "0"))
	float DebrisDensity = 500.0f;

	/** Outward speed planks leave the wreck at, cm/s (plus the skiff's own way
	 *  and a push down the shot line). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shatter", meta = (ClampMin = "0"))
	float DebrisScatterSpeed = 350.0f;

	/** Plank visuals, cycled per plank (SM_WoodBeam_* when the pack exists). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shatter")
	TArray<TSoftObjectPtr<UStaticMesh>> DebrisMeshes;

	/** Spawn the salvage cask reward with the wreckage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Shatter")
	bool bDropSalvage = true;

	// --- Capsize / dead-in-the-water -----------------------------------------

	/** up.Z below this counts as capsizing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Kill", meta = (ClampMin = "-1", ClampMax = "1"))
	float CapsizeUpThreshold = 0.3f;

	/** Seconds of sustained capsize before the skiff is declared dead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Kill", meta = (ClampMin = "0"))
	float CapsizeSustainSeconds = 2.0f;

	// --- API (also the automation entry points) ------------------------------

	/** Apply one fixed step of seek forces, run capsize detection, and fire any
	 *  pending blast. Called from Tick; automation calls it directly. */
	void UpdateSeek(float DeltaSeconds);

	/** True once the skiff has been flipped and gone inert. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Kill")
	bool IsDeadInTheWater() const { return bDeadInTheWater; }

	/** True until it detonates or is killed — still hunting. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Kill")
	bool IsActive() const { return !bDeadInTheWater && !bBlastPending && !bShatterPending; }

	/** Tear the skiff apart NOW: throw DebrisPlankCount floating timber bodies
	 *  (inheriting the hull's way, fanned on deterministic bearings, shoved down
	 *  the shot line) plus a salvage cask, then destroy the skiff. Normally
	 *  reached via a cannonball contact (deferred one step, like the ram blast);
	 *  automation calls it directly from outside the physics step. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Shatter")
	void ShatterFromImpact(const FVector& ImpactLocation, const FVector& ImpactVelocity);

protected:
	virtual void BeginPlay() override;
	virtual void OnConstruction(const FTransform& Transform) override;

private:
	void ApplyHullDimensions();
	void ConfigureBuoyancy();
	UBox3DWorldSubsystem* GetSubsystem() const;
	void Detonate();

	UFUNCTION()
	void HandleContactBegin(AActor* OtherActor, USceneComponent* OtherComponent);

	// Deferred-blast latch: set in the contact handler (during event dispatch),
	// consumed on the next UpdateSeek so all b3 calls happen outside a step.
	bool bBlastPending = false;
	FVector PendingBlastLocation = FVector::ZeroVector;

	// Deferred-shatter latch (cannonball kill), same dispatch discipline. The
	// instigating round is destroyed with the wreck — it SPENT its momentum
	// tearing the hull apart; left alive, ~100 kg of iron still at speed golfs
	// 43 kg planks hundreds of metres (real solver behavior, absurd wreckage).
	bool bShatterPending = false;
	FVector PendingShatterLocation = FVector::ZeroVector;
	FVector PendingShatterVelocity = FVector::ZeroVector;
	TWeakObjectPtr<AActor> PendingShatterInstigator;

	bool bDeadInTheWater = false;
	float CapsizeTimer = 0.0f;
};
