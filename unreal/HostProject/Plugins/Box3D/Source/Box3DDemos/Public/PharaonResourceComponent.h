// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PharaonResourceComponent.generated.h"

class AActor;
class USceneComponent;
class UBox3DBodyComponent;

/** Fired once when fuel first drops below LowFuelFraction ("BINGO FUEL" warning)
 *  and once when it hits empty. Re-armed after a refuel takes fuel back up. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPharaonFuelEvent);

/**
 * "Operation Pharaon" chopper consumables: fuel + gun ammo. Lives on the chopper
 * alongside its Box3D body.
 *
 * Fuel drains only while AIRBORNE (base burn + a collective-scaled surcharge, so
 * a hard climb costs more) and refills while LANDED ON THE MONTE CRISTO'S
 * HELIPAD. Landing is detected two ways, either of which arms the refuel:
 *   - contact: the chopper body's OnBox3DContactBegin/End with the home ship's
 *     shapes (both shapes need bContactEvents), counted so multiple touch points
 *     don't double-toggle;
 *   - proximity: within HelipadRefuelRadius of the ship's helipad face AND under
 *     HelipadRefuelMaxRelSpeed relative speed (a settled landing, not a fly-by).
 *
 * At FuelEmpty the chopper's thrust authority is cut to FuelEmptyThrustFraction
 * (the pawn multiplies its applied thrust by GetThrustAuthorityScale()), so it
 * mushes down under partial lift — autorotation-ish, not a teleport-crash.
 *
 * Testability: the pawn calls UpdateResources() each tick; automation calls it
 * directly and uses SetHelipadContact()/SetFuel()/SetAmmo() to stage states
 * without simulating a full landing.
 */
UCLASS(ClassGroup = (Pharaon), meta = (BlueprintSpawnableComponent))
class BOX3DDEMOS_API UPharaonResourceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPharaonResourceComponent();

	// --- Fuel tuning ---------------------------------------------------------

	/** Full tank, in abstract fuel units (percent-like; endurance = capacity /
	 *  burn). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fuel", meta = (ClampMin = "0"))
	float FuelCapacity = 100.0f;

	/** Base burn while airborne, units/s (hover idle). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fuel", meta = (ClampMin = "0"))
	float FuelBurnPerSecond = 0.6f;

	/** Extra burn per unit of |collective|, units/s — a hard climb drinks fuel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fuel", meta = (ClampMin = "0"))
	float CollectiveFuelBurn = 1.2f;

	/** Refuel rate on the helipad, units/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fuel", meta = (ClampMin = "0"))
	float FuelRefillPerSecond = 10.0f;

	/** Fraction of capacity that trips the OnFuelLow ("BINGO FUEL") warning. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fuel", meta = (ClampMin = "0", ClampMax = "1"))
	float LowFuelFraction = 0.25f;

	/** Thrust authority once the tank is dry [0..1]. 0.2 => mushing autorotation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fuel", meta = (ClampMin = "0", ClampMax = "1"))
	float FuelEmptyThrustFraction = 0.2f;

	// --- Ammo tuning ---------------------------------------------------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Ammo", meta = (ClampMin = "0"))
	int32 AmmoCapacity = 200;

	/** Rounds restocked per second on the helipad. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Ammo", meta = (ClampMin = "0"))
	float AmmoRestockPerSecond = 40.0f;

	/** Infinite magazines still obey reload timing and gun count; successful
	 *  consumption simply leaves the displayed ammunition count unchanged. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Ammo")
	bool bInfiniteAmmo = false;

	// --- Landing detection ---------------------------------------------------

	/** Home ship (the Monte Cristo) whose helipad refuels us. Auto-found at
	 *  BeginPlay if left null. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Resupply")
	TObjectPtr<AActor> HomeShip;

	/** Proximity-refuel radius from the helipad face, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Resupply", meta = (ClampMin = "0"))
	float HelipadRefuelRadius = 900.0f;

	/** Max chopper speed (cm/s) that still counts as "landed" (a settled bird,
	 *  not a strafing pass). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Resupply", meta = (ClampMin = "0"))
	float HelipadRefuelMaxRelSpeed = 250.0f;

	// --- Events --------------------------------------------------------------

	/** Fuel crossed below LowFuelFraction — "PHARAON-1 BINGO FUEL". */
	UPROPERTY(BlueprintAssignable, Category = "Pharaon|Fuel")
	FPharaonFuelEvent OnFuelLow;

	/** Tank ran dry — thrust authority is now cut. */
	UPROPERTY(BlueprintAssignable, Category = "Pharaon|Fuel")
	FPharaonFuelEvent OnFuelEmpty;

	// --- API (also the automation entry points) ------------------------------

	/** Advance fuel/ammo one frame. CollectiveMagnitude is |collective| [0..1];
	 *  the pawn passes its live stick, automation passes a chosen load. */
	void UpdateResources(float DeltaSeconds, float CollectiveMagnitude);

	/** 1.0 with fuel aboard, FuelEmptyThrustFraction when dry. The pawn scales
	 *  its applied thrust by this. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fuel")
	float GetThrustAuthorityScale() const;

	/** Consume Rounds of ammo if available; false (and a "GUNS DRY" log) if not. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Ammo")
	bool TryConsumeAmmo(int32 Rounds = 1);

	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fuel")
	float GetFuel() const { return Fuel; }

	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fuel")
	float GetFuelFraction() const { return FuelCapacity > 0.0f ? Fuel / FuelCapacity : 0.0f; }

	UFUNCTION(BlueprintCallable, Category = "Pharaon|Ammo")
	int32 GetAmmo() const { return Ammo; }

	UFUNCTION(BlueprintCallable, Category = "Pharaon|Ammo")
	bool IsAmmoInfinite() const { return bInfiniteAmmo; }

	/** True while parked on the helipad (contact or proximity). */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Resupply")
	bool IsLanded() const;

	/** Directly set fuel (pickups; automation staging). Re-arms the warnings when
	 *  taken back above the thresholds. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fuel")
	void SetFuel(float NewFuel);

	UFUNCTION(BlueprintCallable, Category = "Pharaon|Ammo")
	void SetAmmo(int32 NewAmmo);

	/** Force the helipad-contact latch (called by the contact handlers; also the
	 *  automation entry point to simulate a landing without a ship). */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Resupply")
	void SetHelipadContact(bool bInContact);

protected:
	virtual void BeginPlay() override;

private:
	UBox3DBodyComponent* GetOwnerBody() const;
	bool IsProximityLanded() const;

	UFUNCTION()
	void HandleContactBegin(AActor* OtherActor, USceneComponent* OtherComponent);
	UFUNCTION()
	void HandleContactEnd(AActor* OtherActor, USceneComponent* OtherComponent);

	float Fuel = 0.0f;
	int32 Ammo = 0;

	// Number of active contact points against the home ship. >0 => on deck.
	int32 HelipadContactCount = 0;

	bool bFuelLowFired = false;
	bool bFuelEmptyFired = false;
	bool bAmmoDryFired = false;
	float RestockRemainder = 0.0f; // fractional ammo carried between frames
};
