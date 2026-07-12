// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PharaonShipPawn.h"
#include "PharaonEnemyShip.generated.h"

/**
 * "Operation Pharaon" hostile man-o'-war — a Box3D-driven galleon that fights
 * back. It is a plain APharaonShipPawn subclass (same emergent hull, buoyancy,
 * flooding, breach and broadside plumbing), plus a deliberately DUMB, fully
 * DETERMINISTIC AI:
 *
 *   1. Sail toward WaypointWorld (arcade helm): hold cruise sail and steer the
 *      rudder proportionally toward the bearing to the waypoint.
 *   2. When TargetActor lies abeam (near the beam, |cos(angle to bow)| within
 *      AbeamCosTolerance) AND within EngagementRangeCm, fire the broadside on the
 *      side the target is on. FireBroadside self-gates on reload/ammo, so it is
 *      safe to request every step.
 *
 * ALL of this runs inside UpdateSail — the ship's fixed-step entry point that
 * automation drives directly and Tick calls once per frame — NOT a separate Tick
 * path, and it uses only the fixed DeltaSeconds and sim-derived pose (no engine
 * wall-clock, no unseeded randomness), so a replay is bit-identical.
 *
 * With neither a waypoint (bHasWaypoint == false) nor a TargetActor the AI is
 * inert: the hull just floats and station-keeps — the state the sink test shoots
 * at.
 */
UCLASS()
class BOX3DDEMOS_API APharaonEnemyShip : public APharaonShipPawn
{
	GENERATED_BODY()

public:
	APharaonEnemyShip();

	/** World point (cm) the AI steers toward when bHasWaypoint is true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI")
	FVector WaypointWorld = FVector::ZeroVector;

	/** Whether the AI has a waypoint to sail to (false = hold station). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI")
	bool bHasWaypoint = false;

	/** The vessel to engage — usually the player's Monte Cristo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI")
	TObjectPtr<AActor> TargetActor;

	/** Max horizontal range (cm) at which the AI will open fire. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI", meta = (ClampMin = "0"))
	float EngagementRangeCm = 12000.0f;

	/** Cruise sail setting [0,1] the AI holds while it has a waypoint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI", meta = (ClampMin = "0", ClampMax = "1"))
	float AICruiseSail = 1.0f;

	/** Proportional rudder gain applied to the (signed) bearing error toward the
	 *  waypoint — how hard the helm chases the heading. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI", meta = (ClampMin = "0"))
	float AITurnGain = 2.5f;

	/** How "abeam" the target must be to fire: fire only when the absolute cosine
	 *  of the angle between the bow and the bearing-to-target is <= this (0 = dead
	 *  abeam only, 1 = any bearing). 0.5 ~= within 60 deg of the beam. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI", meta = (ClampMin = "0", ClampMax = "1"))
	float AbeamCosTolerance = 0.5f;

	/** Runs the AI (steer + fire) then the base sail/rudder physics, all on the
	 *  fixed-step clock. */
	virtual void UpdateSail(float DeltaSeconds) override;

	/** Which broadside the AI would fire at TargetActor right now: +1 starboard,
	 *  -1 port, 0 if it would not fire (no/!valid target, out of range, or not
	 *  abeam). Pure query — a HUD/test hook, no side effects. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|AI")
	int32 GetEngagementSide() const;

private:
	/** Set SailSetting / RudderInput to chase WaypointWorld (no-op when the AI has
	 *  no waypoint, leaving the hull to station-keep). */
	void RunAISteering();
};
