// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettingsBackedByCVars.h"

#include "Box3DSettings.generated.h"

/**
 * Project Settings -> Plugins -> Box3D-UMCP.
 *
 * Simulation frequency, substeps, workers, hit-event threshold, and smoke
 * testing are sampled when a game/PIE world is created. Change them before
 * starting Play or Simulate, then restart that session. Debug draw is read
 * every frame and may be toggled while a world is running. Gravity normally
 * follows the UWorld; a project can explicitly opt into a fixed gravity vector.
 */
UCLASS(config = Engine, defaultconfig, meta = (DisplayName = "Box3D-UMCP"))
class BOX3DRUNTIME_API UBox3DSettings : public UDeveloperSettingsBackedByCVars
{
	GENERATED_BODY()

public:
	UBox3DSettings();

	/** Fixed simulation frequency. Sampled at world creation; restart PIE/SIE
	 * after changing it. */
	UPROPERTY(EditAnywhere, config, Category = "Simulation",
		meta = (ConsoleVariable = "box3d.Hz", ClampMin = "15.0", ClampMax = "240.0", UIMin = "15.0", UIMax = "240.0"))
	float SimulationHz = 60.0f;

	/** Native solver substeps per fixed simulation step. Sampled at world
	 * creation; restart PIE/SIE after changing it. */
	UPROPERTY(EditAnywhere, config, Category = "Simulation",
		meta = (ConsoleVariable = "box3d.SubSteps", ClampMin = "1", ClampMax = "16", UIMin = "1", UIMax = "16"))
	int32 SubStepCount = 4;

	/** Worker count. Zero selects the hardware-based default. Sampled at world
	 * creation; restart PIE/SIE after changing it. */
	UPROPERTY(EditAnywhere, config, Category = "Simulation",
		meta = (ConsoleVariable = "box3d.Workers", ClampMin = "0", UIMin = "0", UIMax = "8"))
	int32 WorkerCount = 0;

	/** Use the owning UWorld's gravity. This is the default because it keeps
	 * Box3D aligned with per-map gravity settings. */
	UPROPERTY(EditAnywhere, config, Category = "Gravity")
	bool bUseWorldGravity = true;

	/** Used only when Use World Gravity is disabled. UE units: cm/s² and UE
	 * axes; converted in Box3DMath at world creation. */
	UPROPERTY(EditAnywhere, config, Category = "Gravity", meta = (EditCondition = "!bUseWorldGravity"))
	FVector GravityCmPerSecondSquared = FVector(0.0, 0.0, -980.0);

	/** Minimum relative collision speed (m/s) for a shape with hit events
	 * enabled. Sampled at world creation; restart PIE/SIE after changing it. */
	UPROPERTY(EditAnywhere, config, Category = "Events",
		meta = (ConsoleVariable = "box3d.HitEventThreshold", ClampMin = "0.0"))
	float HitEventThresholdMetersPerSecond = 1.0f;

	/** Draw joints, shape bounds, and contacts. This is live and intended for
	 * development only; large static scenes can be expensive. */
	UPROPERTY(EditAnywhere, config, Category = "Debug",
		meta = (ConsoleVariable = "box3d.DebugDraw"))
	bool bEnableDebugDraw = false;

	/** Spawn the development falling-sphere smoke scene whenever a Box3D world
	 * is created. This is a diagnostic, not gameplay content. */
	UPROPERTY(EditAnywhere, config, Category = "Debug", AdvancedDisplay,
		meta = (ConsoleVariable = "box3d.SmokeTest"))
	bool bCreateSmokeTestScene = false;
};
