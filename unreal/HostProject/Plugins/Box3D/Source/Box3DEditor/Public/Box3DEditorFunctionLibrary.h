// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Box3DEditorFunctionLibrary.generated.h"

class AActor;

/**
 * Snapshot of the combat pipeline's live state, read from a test hull. Filled by
 * UBox3DEditorFunctionLibrary::GetCombatStats.
 */
USTRUCT(BlueprintType)
struct FBox3DCombatStats
{
	GENERATED_BODY()

	/** Debris chunks currently flying (parked chunks excluded). */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D|Combat")
	int32 DebrisActive = 0;

	/** Total chunk actors owned by the debris pool (its hard cap on live debris). */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D|Combat")
	int32 DebrisPoolSize = 0;

	/** Per-compartment fill fraction [0,1], indexed by compartment (length-major,
	 *  CompartmentGrid.X * CompartmentGrid.Y entries). */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D|Combat")
	TArray<float> CompartmentFills;
};

/**
 * BlueprintCallable glue for the Box3D combat authoring panel (PLAN.md Phase 5).
 * Thin wrappers over the tested combat components; the panel's Editor Utility Widget
 * calls these to spawn a breachable test hull, breach it, and read back stats.
 */
UCLASS()
class BOX3DEDITOR_API UBox3DEditorFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Spawn an anchored, breachable combat test hull (ABox3DCombatTestShip) at
	 * Location — a galleon-keel box with buoyancy, flooding and a debris pool, wired
	 * so the editor's Shift+LMB projectile breaches it. Returns the spawned actor, or
	 * null if the world could not be resolved.
	 */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Combat", meta = (WorldContext = "WorldContextObject"))
	static AActor* SpawnCombatTestShip(UObject* WorldContextObject, FVector Location);

	/**
	 * Breach TestShip amidships at the given tier (1/2/3 -> 150/500/1200 cm^2 hole,
	 * 4/8/12 debris chunks), just below the waterline. Returns false if TestShip is
	 * not an ABox3DCombatTestShip.
	 */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Combat")
	static bool BreachTestShipAmidships(AActor* TestShip, int32 Tier);

	/**
	 * Fill Out with the combat stats of the FIRST ABox3DCombatTestShip found in the
	 * world (scope: first hull only — the panel spawns one test hull). Returns false
	 * if the world can't be resolved or no test hull exists.
	 */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Combat", meta = (WorldContext = "WorldContextObject"))
	static bool GetCombatStats(UObject* WorldContextObject, FBox3DCombatStats& Out);
};
