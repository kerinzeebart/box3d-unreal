// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Box3DCombatTestShip.generated.h"

class UBox3DBodyComponent;
class UBox3DBoxShapeComponent;
class UBox3DBuoyancyComponent;
class UBox3DFloodingComponent;
class UBox3DDebrisPoolComponent;

/**
 * A self-contained, breachable "test hull" the Box3D combat authoring panel drops
 * into the level so a designer can immediately shoot it (Shift+LMB projectile) and
 * watch flooding + debris respond. It is deliberately a small, anchored galleon-keel
 * box with the full combat pipeline wired:
 *
 *   - UBox3DBodyComponent (root, dynamic) — heavily drag-damped so it stays put
 *     (kept dynamic, not kinematic, so the flooding component's added water weight
 *     is actually felt; a kinematic body ignores it).
 *   - UBox3DBoxShapeComponent — a long, narrow keel box with hit + contact events on
 *     so incoming rounds raise OnBox3DHit.
 *   - UBox3DBuoyancyComponent — flat analytic water at WaterLevelZ=0, with an
 *     AutoSampleGrid matched 1:1 to the flooding CompartmentGrid (3x2) so every
 *     compartment contains a buoyancy sample (otherwise the flooding component warns
 *     that a compartment's fill can never remove displaced volume).
 *   - UBox3DFloodingComponent — 3x2 compartments fed by hull breaches.
 *   - UBox3DDebrisPoolComponent — pooled splinter bursts thrown on each hit.
 *
 * OnBox3DHit derives a breach tier from the closing speed (the same energy proxy the
 * PharaonShipPawn uses) and punches a hole + throws debris. The panel can also breach
 * it directly via BreachAmidships (see UBox3DEditorFunctionLibrary).
 *
 * This actor lives in Box3DEditor and does NOT depend on Box3DDemos; the small
 * speed->tier and tier->(area,debris) mappings are reimplemented locally.
 */
UCLASS(NotPlaceable)
class BOX3DEDITOR_API ABox3DCombatTestShip : public AActor
{
	GENERATED_BODY()

public:
	ABox3DCombatTestShip();

	/** Keel-box half extents (cm). Long, narrow, shallow — galleon-keel-ish. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Combat")
	FVector HullHalfExtent = FVector(1200.0, 300.0, 200.0);

	/** Hull mass density (kg/m^3). Below the fluid density so she floats. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Combat", meta = (ClampMin = "0"))
	float HullDensity = 500.0f;

	// --- Components ----------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Box3D|Combat")
	TObjectPtr<UBox3DBodyComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Box3D|Combat")
	TObjectPtr<UBox3DBoxShapeComponent> Hull;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Box3D|Combat")
	TObjectPtr<UBox3DBuoyancyComponent> Buoyancy;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Box3D|Combat")
	TObjectPtr<UBox3DFloodingComponent> Flooding;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Box3D|Combat")
	TObjectPtr<UBox3DDebrisPoolComponent> Debris;

	/**
	 * Punch a Tier 1/2/3 breach at mid-length, just below the waterline, and throw
	 * the matching debris burst: Tier 1 -> 150 cm^2 / 4 chunks, Tier 2 -> 500 / 8,
	 * Tier 3 -> 1200 / 12. Tiers outside [1,3] are clamped into range. Safe to call
	 * post-BeginPlay (event-dispatch phase); no simulation step is running.
	 */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Combat")
	void BreachAmidships(int32 Tier);

	UBox3DFloodingComponent* GetFlooding() const { return Flooding; }
	UBox3DDebrisPoolComponent* GetDebris() const { return Debris; }

	/** Map a closing speed (cm/s) to a breach tier (0 = below the breach floor). */
	static int32 SpeedToTier(float ApproachSpeedCmS);
	/** Map a tier (1..3) to its hole area (cm^2) and debris chunk count. */
	static void TierToBreach(int32 Tier, float& OutHoleAreaCm2, int32& OutDebrisCount);

protected:
	virtual void BeginPlay() override;

private:
	/** OnBox3DHit listener: speed -> tier -> breach + debris. */
	UFUNCTION()
	void HandleHullHit(AActor* OtherActor, FVector ImpactPoint, FVector ImpactNormal, float ApproachSpeedCmS);
};
