// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettingsBackedByCVars.h"
#include "Box3DCombatSettings.generated.h"

/**
 * Live-tunable Operation Pharaon combat knobs, surfaced at
 * Project Settings -> Plugins -> "Pharaon Physics Combat" and backed by four
 * console variables so a designer can retune the feel mid-Simulate:
 *
 *     box3d.combat.ImpulseScale     (float, default 2.0)
 *     box3d.combat.DebrisMaxActive  (int,   default 150)
 *     box3d.combat.FloodRateScale   (float, default 1.0)
 *     box3d.combat.DebrisBurstScale (float, default 1.0)
 *
 * READ-PER-STEP semantics (this is the whole point). The world-creation CVars
 * (box3d.SimHz, box3d.Workers, box3d.HitEventThreshold, ...) are read ONCE by
 * UBox3DWorldSubsystem when it builds the b3World, so changing them after Play
 * has no effect until the world is recreated. These combat CVars are the
 * opposite: each use site reads the live value every step / every call through a
 * cached `static IConsoleVariable*` (FindConsoleVariable is done once; GetFloat/
 * GetInt per read is cheap). So typing `box3d.combat.FloodRateScale 5` in the
 * console mid-Simulate immediately speeds the flooding of a breached hull.
 *
 * The exact use-site formulas (documented here so the semantics live in one
 * place; each use site also carries a one-line reminder):
 *
 *  - box3d.combat.FloodRateScale  (UBox3DFloodingComponent, Box3DWater)
 *      Each step, every unplugged breach's Torricelli inflow is multiplied by
 *      FloodRateScale:  InflowCm3 *= FloodRateScale.
 *      1.0 = shipped behaviour; 0 = fill frozen; >1 = faster flooding. The pump
 *      and the flood-water weight/free-surface paths are unchanged.
 *
 *  - box3d.combat.DebrisBurstScale + box3d.combat.DebrisMaxActive
 *      (UBox3DDebrisPoolComponent, Box3DRuntime; consulted each SpawnBurst)
 *      Requested burst count is first scaled:
 *          EffectiveCount = FloorToInt(Count * DebrisBurstScale).
 *      DebrisMaxActive is a cap on CONCURRENTLY active chunks; SpawnBurst clamps
 *      so GetActiveCount() never exceeds min(PoolSize, DebrisMaxActive) after the
 *      burst (new chunks are limited to the remaining headroom; the shortfall is
 *      met by recycling already-active chunks, which does not raise the count).
 *
 *  - box3d.combat.ImpulseScale  (APharaonShipPawn::HandleHullHit, Box3DDemos)
 *      A global multiplier on the computed extra "juice" impulse:
 *          ExtraImpulse = (HitImpulseScale - 1) * MassProxyKg * ApproachSpeedCmS
 *                         * box3d.combat.ImpulseScale.
 *      1.0 = no change to the pawn's own HitImpulseScale effect; 0 = juice off;
 *      the shipped default 2.0 doubles the knock-back for a punchier feel.
 *
 * Determinism: a CVar read is deterministic within a run as long as the value is
 * not changed mid-run, so recorded/replayed runs and the FloodingIsDeterministic
 * test stay bit-identical (same CVar values in both runs). Changing a value live
 * intentionally changes the simulation -- that is the feature, not a regression.
 */
UCLASS(config = Engine, defaultconfig, meta = (DisplayName = "Pharaon Physics Combat"))
class BOX3DRUNTIME_API UBox3DCombatSettings : public UDeveloperSettingsBackedByCVars
{
	GENERATED_BODY()

public:
	UBox3DCombatSettings();

	/** Global multiplier on the extra combat "juice" impulse dumped on a hull hit
	 *  (see box3d.combat.ImpulseScale above). 1 = no change, 0 = juice off. */
	UPROPERTY(EditAnywhere, config, Category = "Combat",
		meta = (ConsoleVariable = "box3d.combat.ImpulseScale", ClampMin = "0.0",
			DisplayName = "Hit Impulse Scale"))
	float ImpulseScale = 2.0f;

	/** Cap on concurrently active debris chunks; a burst clamps so the live count
	 *  never exceeds this (also bounded by the pool size). */
	UPROPERTY(EditAnywhere, config, Category = "Combat",
		meta = (ConsoleVariable = "box3d.combat.DebrisMaxActive", ClampMin = "0",
			DisplayName = "Debris Max Active"))
	int32 DebrisMaxActive = 150;

	/** Per-step multiplier on every breach's Torricelli inflow. 1 = shipped,
	 *  0 = fill frozen, >1 = faster flooding. */
	UPROPERTY(EditAnywhere, config, Category = "Combat",
		meta = (ConsoleVariable = "box3d.combat.FloodRateScale", ClampMin = "0.0",
			DisplayName = "Flood Rate Scale"))
	float FloodRateScale = 1.0f;

	/** Multiplier on the requested chunk count of each debris burst. */
	UPROPERTY(EditAnywhere, config, Category = "Combat",
		meta = (ConsoleVariable = "box3d.combat.DebrisBurstScale", ClampMin = "0.0",
			DisplayName = "Debris Burst Scale"))
	float DebrisBurstScale = 1.0f;
};
