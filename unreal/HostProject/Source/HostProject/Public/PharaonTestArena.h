// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PharaonTestArena.generated.h"

class ABox3DBodyActor;
class APharaonShipPawn;
class UStaticMesh;

/**
 * Code-built smoke-test scene for the Operation Pharaon chopper. On BeginPlay it
 * spawns (all as real Box3D bodies):
 *   - a static ground slab on the "land" side (top at the actor Z),
 *   - a water zone (no ground) with a buoyant raft + two floating cargo cubes
 *     carrying UBox3DBuoyancyComponents,
 *   - a cargo cube resting on the land slab.
 *
 * Enough to fly the chopper, winch a crate off the water, and drop it on land.
 * Place one of these plus an APharaonChopperPawn in a map and press Play.
 */
UCLASS()
class HOSTPROJECT_API APharaonTestArena : public AActor
{
	GENERATED_BODY()

public:
	APharaonTestArena();

	/** Flat water height for the water zone, relative to the actor Z (cm). */
	UPROPERTY(EditAnywhere, Category = "Pharaon|Arena")
	float WaterLevelZ = 0.0f;

	/** Fluid density for buoyancy (kg/m^3). */
	UPROPERTY(EditAnywhere, Category = "Pharaon|Arena", meta = (ClampMin = "0"))
	float FluidDensity = 1000.0f;

	/** Spawn a player-sailable ship (APharaonShipPawn) on the water zone, loaded
	 *  with deck cargo, so PIE has land + floating crates + ship + chopper. */
	UPROPERTY(EditAnywhere, Category = "Pharaon|Arena")
	bool bSpawnShip = true;

	/** How many crates to lash to the ship's deck. */
	UPROPERTY(EditAnywhere, Category = "Pharaon|Arena", meta = (ClampMin = "0"))
	int32 ShipDeckCargoCount = 6;

	/** Arm the Operation Pharaon defense loop (APharaonGameMode director spawns
	 *  hostile-skiff waves against the ship). Default false so existing tests and
	 *  a plain fly-around PIE stay calm. Requires bSpawnShip. */
	UPROPERTY(EditAnywhere, Category = "Pharaon|Arena")
	bool bSpawnGameLoop = false;

protected:
	virtual void BeginPlay() override;

private:
	/** Spawn a box body actor with a matching visual cube + Box3D box shape. */
	ABox3DBodyActor* SpawnBox(const FVector& WorldCenter, const FVector& HalfExtentCm,
		bool bStatic, float Density, float Friction = 0.6f);

	/** Attach a buoyancy component (flat water at WaterLevelZ + a gentle wave). */
	void MakeBuoyant(ABox3DBodyActor* Actor);

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;
};
