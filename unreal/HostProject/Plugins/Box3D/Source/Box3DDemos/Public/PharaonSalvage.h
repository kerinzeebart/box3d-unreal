// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PharaonSalvage.generated.h"

class APharaonShipPawn;
class UBox3DBodyComponent;
class UBox3DBoxShapeComponent;
class UBox3DBuoyancyComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Floating salvage cask left bobbing in the wreckage of a shattered raider —
 * the reward half of the Operation Pharaon loop: sink them with the broadside,
 * then sail the Monte Cristo through the debris field to rearm.
 *
 * It is a real Box3D body on the same water as everything else (low-density
 * cask + buoyancy in WaterBody surface mode with analytic fallback), so it
 * drifts on the swell and blast waves genuinely scatter it — the prize can
 * bob away from a lazy helmsman.
 *
 * Collection is proximity: once the target ship's hull passes within
 * CollectRadius, the cask is craned aboard — AmmoValue rounds restocked
 * through the ship's resource component and HullRepairAmount of damage undone
 * by the carpenter — and the actor despawns. UpdateSalvage() is the fixed-step
 * entry point; automation calls it directly.
 */
UCLASS()
class BOX3DDEMOS_API APharaonSalvage : public AActor
{
	GENERATED_BODY()

public:
	APharaonSalvage();

	virtual void Tick(float DeltaSeconds) override;
	virtual void OnConstruction(const FTransform& Transform) override;

	// --- Components ----------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBodyComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Cask;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> CaskMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBuoyancyComponent> Buoyancy;

	// --- Cask ----------------------------------------------------------------

	/** Cask half-extents, cm (~0.8 x 0.8 x 1.0 m barrel). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Cask")
	FVector CaskHalfExtent = FVector(40.0, 40.0, 52.0);

	/** Cask density, kg/m^3. Slightly above half water density so roughly half
	 *  the barrel stays visible without appearing to perch on the surface. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Cask", meta = (ClampMin = "0"))
	float CaskDensity = 550.0f;

	/** Barrel visual; fitted to the cask box when the art pack is present. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Cask")
	TSoftObjectPtr<UStaticMesh> CaskMeshOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Water")
	float WaterLevelZ = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Water", meta = (ClampMin = "0"))
	float FluidDensity = 1000.0f;

	// --- Collection ----------------------------------------------------------

	/** The ship that can crane this aboard. Auto-found at BeginPlay when null. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Collect")
	TObjectPtr<APharaonShipPawn> TargetShip;

	/** Horizontal ship-to-cask distance that collects it, cm. Slightly beyond
	 *  the half beam so brushing past the wreck is enough. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Collect", meta = (ClampMin = "0"))
	float CollectRadius = 1500.0f;

	/** Cannon rounds restocked on pickup. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Collect", meta = (ClampMin = "0"))
	int32 AmmoValue = 6;

	/** Hull damage undone on pickup (received-impulse units, kg*cm/s — the same
	 *  scale ApplyHullDamage books). Two casks roughly cancel one skiff ram. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Collect", meta = (ClampMin = "0"))
	float HullRepairAmount = 2.0e6f;

	/** Uncollected casks despawn after this long, seconds (litter control). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Collect", meta = (ClampMin = "0"))
	float MaxLifetimeSeconds = 300.0f;

	// --- API (also the automation entry point) --------------------------------

	/** One fixed step: lazy-find the ship, check proximity, collect. Called from
	 *  Tick; automation calls it directly. */
	void UpdateSalvage(float DeltaSeconds);

protected:
	virtual void BeginPlay() override;

private:
	void ApplyCaskSetup();
	void ConfigureBuoyancy();
	void Collect();

	float LifeSeconds = 0.0f;
};
