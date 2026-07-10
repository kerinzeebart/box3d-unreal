// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "PharaonShipPawn.generated.h"

class UStaticMeshComponent;
class USpringArmComponent;
class UCameraComponent;
class UBox3DBodyComponent;
class UBox3DBoxShapeComponent;
class UBox3DBuoyancyComponent;
class UBox3DWorldSubsystem;
class ABox3DBodyActor;
class UInputMappingContext;
class UInputAction;
struct FInputActionValue;

/**
 * "Operation Pharaon" player-sailable galleon — a Box3D-driven ship whose motion
 * is ENTIRELY emergent from rigid-body forces (no Chaos, no scripted heel).
 *
 * Hull: a compound Box3D body — a long keel box plus a sterncastle, forecastle
 * and a flat helipad box on the sterncastle top, all shape children of the body
 * root. Placeholder engine-cube visuals are scaled to each box; every dimension
 * and attach point is a UPROPERTY so a galleon art pack drops in by resizing,
 * not recoding (see OnConstruction).
 *
 * Flotation: a UBox3DBuoyancyComponent with an explicit wide-base sample grid
 * along the keel. Righting torque is purely geometric — a sample on the low side
 * sinks deeper, gains buoyancy and rights the ship. Nothing fakes roll.
 *
 * Propulsion (all through UBox3DBodyComponent, every fixed step in UpdateSail):
 *   Sail : a scalar sail force = SailSetting * WindStrength * max(0, dot(wind,
 *          forward) + SailStallOffset) directed along the world wind, applied at
 *          MastForcePoint (high above the deck). Sailing downwind is fastest;
 *          pointing into the wind stalls. Because the force acts well above the
 *          centre of mass, a cross-wind component HEELS the ship — the lean is
 *          an emergent couple, not a scripted roll.
 *   Rudder: a yaw torque about the body-up axis, scaled by forward speed so
 *          there is no steerage way at rest and full authority under way,
 *          clamped at MaxRudderTorque. No roll-into-turn term is added; a
 *          symmetric hull develops none, and we do not fake it.
 *
 * Camera: a spring-arm chase cam behind/above that tracks the hull's heading
 * (yaw) but ignores heel/pitch (updated in Tick, not physics).
 *
 * Testability: input handlers set desired-input scalars; UpdateSail() consumes
 * them. Automation drives UpdateSail()/SpawnDeckCargo() directly and never
 * simulates EnhancedInput.
 */
UCLASS()
class HOSTPROJECT_API APharaonShipPawn : public APawn
{
	GENERATED_BODY()

public:
	APharaonShipPawn();

	virtual void Tick(float DeltaSeconds) override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void PawnClientRestart() override;

	// --- Components ----------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBodyComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Keel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Sterncastle;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Forecastle;

	/** Flat, high-friction landing zone on the sterncastle top. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Helipad;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBuoyancyComponent> Buoyancy;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> KeelMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> SterncastleMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> ForecastleMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> HelipadMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UCameraComponent> Camera;

	// --- Hull geometry (resize these for the art pack) -----------------------

	/** Main keel/hull box half-extents (cm). X=half length, Y=half beam,
	 *  Z=half hull depth. ~ (900,220,150) is an 18 m galleon. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector KeelHalfExtent = FVector(900.0, 220.0, 150.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector SterncastleHalfExtent = FVector(250.0, 200.0, 150.0);

	/** Sterncastle centre in body-local space (cm). Aft (-X), raised above the deck. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector SterncastleCenter = FVector(-620.0, 0.0, 300.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector ForecastleHalfExtent = FVector(200.0, 180.0, 120.0);

	/** Forecastle centre in body-local space (cm). Fore (+X). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector ForecastleCenter = FVector(700.0, 0.0, 270.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector HelipadHalfExtent = FVector(250.0, 200.0, 12.0);

	/** Helipad centre in body-local space (cm); sits on the sterncastle top. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector HelipadCenter = FVector(-620.0, 0.0, 462.0);

	/** Keel mass density (kg/m^3). The dominant draft control: lower = floats
	 *  higher. Resting keel submersion ~= (keel mass + superstructure) /
	 *  (FluidDensity * keel volume). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull", meta = (ClampMin = "0"))
	float KeelDensity = 400.0f;

	/** Superstructure (castles + helipad) density (kg/m^3). Kept light so the
	 *  castles add trim, not bulk, to the displacement sum. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull", meta = (ClampMin = "0"))
	float SuperstructureDensity = 150.0f;

	/** Deck/hull friction — grip for deck cargo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull", meta = (ClampMin = "0"))
	float HullFriction = 0.7f;

	/** Helipad friction — keeps a landed chopper from sliding off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull", meta = (ClampMin = "0"))
	float HelipadFriction = 1.2f;

	// --- Buoyancy tuning -----------------------------------------------------

	/** Flat resting water height, world Z (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy")
	float WaterLevelZ = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "0"))
	float FluidDensity = 1000.0f;

	/** Per-sample linear drag (N per m/s). High values settle bob/surge fast
	 *  (the ship glides to rest instead of bobbing) at the cost of top speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "0"))
	float BuoyancyLinearDrag = 20000.0f;

	/** Angular drag (N*m per rad/s) — damps roll/pitch/yaw wobble so heel
	 *  settles to a steady lean. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "0"))
	float BuoyancyAngularDrag = 50000.0f;

	/** Keel sample grid: columns along length (X). More = smoother pitch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "1"))
	int32 SampleGridLength = 4;

	/** Keel sample grid: rows across beam (Y). >=2 gives roll righting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "1"))
	int32 SampleGridBeam = 2;

	/** Fraction of the keel half-extents the sample grid spans (0..1). Wider
	 *  (near 1) = stiffer roll righting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "0.1", ClampMax = "1"))
	float SampleSpanFraction = 0.85f;

	/** Body-local Z of the sample plane (cm). Raise to sit the ship deeper
	 *  (more draft); lower to float higher. Fine draft trim. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy")
	float SampleDepthLocalZ = 0.0f;

	// --- Sail propulsion -----------------------------------------------------

	/** World wind travel direction (need not be normalised). The ship is driven
	 *  along this vector; a cross-wind component heels it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail")
	FVector WindDirection = FVector(1.0, 0.35, 0.0);

	/** Peak sail drive force at full sheet running downwind, in Newtons. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail", meta = (ClampMin = "0"))
	float WindStrength = 120000.0f;

	/** Stall offset added to dot(wind,forward): >0 lets a beam reach still draw.
	 *  Pointing into the wind (dot <= -offset) produces zero drive. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail", meta = (ClampMin = "0", ClampMax = "1"))
	float SailStallOffset = 0.3f;

	/** How fast W/S trims the sail in/out (sail-setting units per second). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail", meta = (ClampMin = "0"))
	float SailTrimRate = 0.6f;

	/** Body-local point the sail force is applied at (cm). Height above the deck
	 *  is the heel lever arm: higher = more lean for the same drive. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail")
	FVector MastForcePoint = FVector(0.0, 0.0, 900.0);

	// --- Rudder --------------------------------------------------------------

	/** Yaw torque per unit rudder, scaled by mass and speed. Turn authority. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Rudder", meta = (ClampMin = "0"))
	float RudderYawGain = 18000.0f;

	/** Forward speed (cm/s) at which the rudder reaches full authority. Below
	 *  it, authority scales down linearly — no steerage way at rest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Rudder", meta = (ClampMin = "1"))
	float RudderFullSpeedCmS = 300.0f;

	/** Absolute clamp on rudder yaw torque (UE units, kg*cm^2/s^2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Rudder", meta = (ClampMin = "0"))
	float MaxRudderTorque = 4.0e9f;

	// --- Camera --------------------------------------------------------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Camera")
	float CameraPitchDegrees = -35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Camera", meta = (ClampMin = "0"))
	float CameraDistance = 3000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Camera", meta = (ClampMin = "0"))
	float CameraLagSpeed = 3.0f;

	// --- Deck cargo ----------------------------------------------------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Cargo")
	FVector CrateHalfExtent = FVector(60.0, 60.0, 60.0);

	/** Crate density (kg/m^3). Below FluidDensity so an overboard crate floats
	 *  at (density/FluidDensity) submersion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Cargo", meta = (ClampMin = "0"))
	float CrateDensity = 400.0f;

	/** Crate friction — high so cargo genuinely rides the deck and shifts only
	 *  under hard heel/turns. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Cargo", meta = (ClampMin = "0"))
	float CrateFriction = 0.8f;

	// --- Input assets (optional designer overrides) --------------------------
	// Left null => the pawn builds equivalents in C++ at construction.

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputMappingContext> MappingContext;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> SheetAction;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> RudderAction;

	// --- Sailing API (also the automation entry points) ----------------------

	/** Set the raw sheet axis, [-1,1]: +1 trims sail IN, -1 eases OUT. Integrated
	 *  by UpdateSail into SailSetting. */
	void SetSheetInput(float In) { SheetInput = FMath::Clamp(In, -1.0f, 1.0f); }

	/** Directly set the sail setting, [0,1] (test entry point). */
	void SetSailSetting(float In) { SailSetting = FMath::Clamp(In, 0.0f, 1.0f); }

	float GetSailSetting() const { return SailSetting; }

	/** Set the rudder axis, [-1,1] (starboard/right positive). */
	void SetRudderInput(float In) { RudderInput = FMath::Clamp(In, -1.0f, 1.0f); }

	/** Horizontal speed over water, in knots. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Sail")
	float GetSpeedKnots() const;

	/** World location of the helipad landing surface (its top face centre). */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Deck")
	FVector GetHelipadWorldLocation() const;

	/** Apply one fixed step of sail + rudder forces. Called from Tick; automation
	 *  calls it directly (once per fixed step). */
	void UpdateSail(float DeltaSeconds);

	/** Spawn Count friction-stacked crate bodies resting on the deck between the
	 *  castles. Crates carry buoyancy components so they float if they go
	 *  overboard. Returns the number actually spawned. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Deck")
	int32 SpawnDeckCargo(int32 Count);

	// --- Damage / survival (the Monte Cristo's condition) --------------------

	/** Accumulated hull damage past which the ship is lost, in received-impulse
	 *  units (kg*cm/s). Tuned so a handful of skiff rams breaches her. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "1"))
	float HullDamageThreshold = 1.0e7f;

	/** Running total of the impulse magnitude the hull has absorbed (kg*cm/s). */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Pharaon|Damage")
	float HullDamage = 0.0f;

	/** Book damage from an absorbed impulse magnitude (kg*cm/s). Thematic log. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Damage")
	void ApplyHullDamage(float ReceivedImpulseMagnitude);

	UFUNCTION(BlueprintCallable, Category = "Pharaon|Damage")
	float GetHullDamage() const { return HullDamage; }

	/** Hull integrity as a percentage [0..100]. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Damage")
	float GetHullIntegrityPercent() const;

	/** Deck-cargo bodies spawned by SpawnDeckCargo, tracked so the game mode can
	 *  count how many have gone overboard. */
	const TArray<TWeakObjectPtr<ABox3DBodyActor>>& GetDeckCargo() const { return DeckCargo; }

protected:
	virtual void BeginPlay() override;

private:
	UBox3DWorldSubsystem* GetSubsystem() const;
	void ApplyHullDimensions();
	void ConfigureBuoyancy();
	void BuildDefaultInput();
	void UpdateCamera();
	ABox3DBodyActor* SpawnCrate(const FVector& LocalCenter);

	// Enhanced Input callbacks.
	void OnSheet(const FInputActionValue& Value);
	void OnRudder(const FInputActionValue& Value);

	// Desired-input state.
	float SheetInput = 0.0f;   // raw W/S axis
	float SailSetting = 0.0f;  // integrated sail setting [0,1]
	float RudderInput = 0.0f;

	bool bLoggedUnderway = false;
	float KnotsLogAccumulator = 0.0f;

	// Deck cargo spawned via SpawnDeckCargo, tracked for the loss condition.
	TArray<TWeakObjectPtr<ABox3DBodyActor>> DeckCargo;
};
