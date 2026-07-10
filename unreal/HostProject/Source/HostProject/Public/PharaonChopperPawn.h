// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "PharaonChopperPawn.generated.h"

class UStaticMeshComponent;
class USpringArmComponent;
class UCameraComponent;
class UBox3DBodyComponent;
class UBox3DBoxShapeComponent;
class UBox3DDistanceJointComponent;
class UBox3DWorldSubsystem;
class UPharaonResourceComponent;
class UInputMappingContext;
class UInputAction;
struct FInputActionValue;

/**
 * "Operation Pharaon" security helicopter — a top-down / Desert-Strike-feel
 * chopper driven ENTIRELY by Box3D forces (no Chaos, no character movement).
 *
 * Flight model (runs every Tick, all through UBox3DBodyComponent):
 *   Collective : vertical thrust along the BODY up axis (tilting the body
 *                therefore steals vertical lift and buys lateral acceleration).
 *                Base thrust always cancels weight (m*g through the unit
 *                conversions); an optional altitude-hold PD assist holds a
 *                target altitude hands-off.
 *   Cyclic     : a clamped tilt target; a PD torque leans the body-up vector
 *                toward it, so thrust banks the chopper into the direction of
 *                travel.
 *   Yaw        : torque about the body up axis.
 *
 * The spring-arm camera is NOT physics: it follows position with lag but keeps
 * a fixed world orientation (a clean top-down chase).
 *
 * Testability: the input handlers set desired-input scalars; UpdateFlight()
 * consumes them. Automation drives UpdateFlight() / WinchAttach() directly and
 * never simulates EnhancedInput.
 */
UCLASS()
class HOSTPROJECT_API APharaonChopperPawn : public APawn
{
	GENERATED_BODY()

public:
	APharaonChopperPawn();

	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void PawnClientRestart() override;

	// --- Components ----------------------------------------------------------

	/** Visual fuselage + the driven root the Box3D body writes its pose onto. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> FuselageMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBodyComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Hull;

	/** Winch cable joint at the belly hardpoint. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DDistanceJointComponent> Winch;

	/** Fuel + ammo consumables (refuel/rearm on the Monte Cristo's helipad). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UPharaonResourceComponent> Resources;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UCameraComponent> Camera;

	// --- Flight-model tuning -------------------------------------------------

	/** Max cyclic bank angle in degrees. Bigger = steeper banks and stronger
	 *  lateral acceleration for full stick (more aggressive to fly). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Flight", meta = (ClampMin = "1", ClampMax = "60"))
	float MaxTiltDegrees = 20.0f;

	/** Extra thrust at full collective as a fraction of hover weight. 1.0 =>
	 *  full up is 2x weight (climb), full down is 0 (free fall). Controls
	 *  climb/descent punch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Flight", meta = (ClampMin = "0"))
	float CollectiveAuthority = 1.0f;

	/** Cyclic PD proportional gain: torque per unit of up-vector error, scaled
	 *  by mass. Higher snaps to the commanded bank faster (risks wobble). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Flight", meta = (ClampMin = "0"))
	float CyclicResponseGain = 300000.0f;

	/** Cyclic PD derivative gain: pitch/roll rate damping, scaled by mass.
	 *  Higher = less wobble but more sluggish. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Flight", meta = (ClampMin = "0"))
	float CyclicDampingGain = 50000.0f;

	/** Yaw torque per unit yaw input, scaled by mass. Controls turn rate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Flight", meta = (ClampMin = "0"))
	float YawRateGain = 50000.0f;

	/** Hold altitude hands-off when the collective stick is centred. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Flight")
	bool bAltitudeHold = true;

	/** Altitude-hold proportional gain (1/s^2): restoring accel per cm of error. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Flight", meta = (ClampMin = "0"))
	float AltitudeHoldP = 6.0f;

	/** Altitude-hold derivative gain (1/s): vertical-velocity damping. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Flight", meta = (ClampMin = "0"))
	float AltitudeHoldD = 4.0f;

	// --- Winch tuning --------------------------------------------------------

	/** How far below the belly the winch line reaches, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Winch", meta = (ClampMin = "0"))
	float WinchRange = 1500.0f;

	/** Cable reel/pay-out speed at full input, in cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Winch", meta = (ClampMin = "0"))
	float WinchSpeed = 300.0f;

	/** Winch motor force in Newtons — how much load the cable can lift. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Winch", meta = (ClampMin = "0"))
	float WinchMaxForceN = 20000.0f;

	// --- Gun tuning ----------------------------------------------------------

	/** Impulse a gun round dumps into the body it hits, kg*cm/s. Sized to flip a
	 *  skiff or scatter deck cargo (the Desert Strike kinetic feel). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Gun", meta = (ClampMin = "0"))
	float GunImpulse = 1.2e6f;

	/** Effective gun range, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Gun", meta = (ClampMin = "0"))
	float GunRange = 20000.0f;

	// --- Input assets (optional designer overrides) --------------------------
	// Left null => the pawn builds equivalents in C++ at construction.

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputMappingContext> MappingContext;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> CollectiveAction;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> CyclicAction;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> YawAction;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> WinchToggleAction;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> WinchReelAction;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> FireGunAction;

	// --- Flight-model API (also the automation entry points) -----------------

	/** Thrust needed to hover, in Newtons (= m*g through the conversions).
	 *  Logged at BeginPlay as a MONTE CRISTO diagnostic. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Flight")
	float GetHoverThrustNewtons() const;

	/** Set the collective stick, [-1,1] (up positive). */
	void SetCollectiveInput(float In) { CollectiveInput = FMath::Clamp(In, -1.0f, 1.0f); }

	/** Set the 2D cyclic stick: X = pitch (forward +), Y = roll (right +). */
	void SetCyclicInput(FVector2D In) { CyclicInput = In.GetClampedToMaxSize(1.0f); }

	/** Set the yaw stick, [-1,1] (nose-right positive). */
	void SetYawInput(float In) { YawInput = FMath::Clamp(In, -1.0f, 1.0f); }

	/** Set the winch reel stick, [-1,1]: negative reels IN, positive pays OUT. */
	void SetWinchReelInput(float In) { WinchReelInput = FMath::Clamp(In, -1.0f, 1.0f); }

	/** Apply one frame of flight forces/torques + winch motor. Called from Tick;
	 *  automation calls it directly (once per fixed step). */
	void UpdateFlight(float DeltaSeconds);

	/** Fire a straight-down line trace and attach the winch to the body it hits
	 *  (if any) within WinchRange. Returns true on a successful attach. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Winch")
	bool WinchAttach();

	/** Release the winch cable. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Winch")
	void WinchRelease();

	/** F: attach if free, release if attached. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Winch")
	void WinchToggle();

	bool IsWinchAttached() const;

	/** Current collective stick magnitude [0..1] (read by the resource model for
	 *  the climb fuel surcharge). */
	float GetCollectiveMagnitude() const { return FMath::Abs(CollectiveInput); }

	// --- Gun API (also the automation entry point) ---------------------------

	/** Fire one round: consume ammo, line-trace from Start along Dir, and drive
	 *  GunImpulse into the hit body at the impact point. Returns true if a body
	 *  was struck. No-op (and a "GUNS DRY" log) when out of ammo. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Gun")
	bool FireGunAt(const FVector& Start, const FVector& Dir);

	/** LMB: fire along the camera's aim. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Gun")
	bool FireGun();

protected:
	virtual void BeginPlay() override;

private:
	UBox3DWorldSubsystem* GetSubsystem() const;
	void BuildDefaultInput();

	// Enhanced Input callbacks.
	void OnCollective(const FInputActionValue& Value);
	void OnCyclic(const FInputActionValue& Value);
	void OnYaw(const FInputActionValue& Value);
	void OnWinchReel(const FInputActionValue& Value);
	void OnWinchToggle(const FInputActionValue& Value);
	void OnFireGun(const FInputActionValue& Value);

	// Desired-input state, written by handlers, read by UpdateFlight.
	float CollectiveInput = 0.0f;
	FVector2D CyclicInput = FVector2D::ZeroVector;
	float YawInput = 0.0f;
	float WinchReelInput = 0.0f;

	// Altitude-hold target (cm, world Z); tracks the chopper while the collective
	// stick is active, then holds when released.
	float TargetAltitude = 0.0f;
	bool bLoggedAirborne = false;
};
