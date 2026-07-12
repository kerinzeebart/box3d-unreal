// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonEnemyShip.h"
#include "PharaonLog.h"

#include "Box3DBodyComponent.h"

APharaonEnemyShip::APharaonEnemyShip()
{
	// An AI hull, not the player's: never auto-possess player 0 (the Monte Cristo
	// keeps it). Everything else inherits from APharaonShipPawn.
	AutoPossessPlayer = EAutoReceiveInput::Disabled;
}

int32 APharaonEnemyShip::GetEngagementSide() const
{
	const AActor* Tgt = TargetActor.Get();
	if (!Tgt || !Body || !Body->HasValidBody())
	{
		return 0;
	}

	FVector ToTarget = Tgt->GetActorLocation() - GetActorLocation();
	ToTarget.Z = 0.0;
	const double Dist = ToTarget.Size();
	if (Dist < 1.0 || Dist > double(EngagementRangeCm))
	{
		return 0; // out of range (or on top of us)
	}
	const FVector ToTargetDir = ToTarget / Dist;

	FVector Fwd = GetActorForwardVector();
	Fwd.Z = 0.0;
	Fwd = Fwd.GetSafeNormal();
	// |cos| between bow and bearing: 0 = dead abeam, 1 = dead ahead/astern.
	const double AlongBow = FMath::Abs(FVector::DotProduct(ToTargetDir, Fwd));
	if (AlongBow > double(AbeamCosTolerance))
	{
		return 0; // target too fine off the bow/quarter — not a beam shot
	}

	// Same handedness as SelectFiringSide: body +Y is starboard, so a target with
	// a non-negative projection on the right vector is a starboard (+1) shot. Pure
	// UE space — no Box3D conversion.
	FVector Right = GetActorRightVector();
	Right.Z = 0.0;
	Right = Right.GetSafeNormal();
	return (FVector::DotProduct(ToTargetDir, Right) >= 0.0) ? 1 : -1;
}

void APharaonEnemyShip::RunAISteering()
{
	if (!bHasWaypoint || !Body || !Body->HasValidBody())
	{
		return; // no waypoint: hold station (leave sail/rudder inputs untouched).
	}

	FVector ToGoal = WaypointWorld - GetActorLocation();
	ToGoal.Z = 0.0;
	const double GoalDist = ToGoal.Size();

	// Hold cruise sail while under orders.
	SetSailSetting(AICruiseSail);

	if (GoalDist < 1.0)
	{
		SetRudderInput(0.0f); // sitting on the waypoint
		return;
	}
	const FVector ToGoalDir = ToGoal / GoalDist;

	FVector Right = GetActorRightVector();
	Right.Z = 0.0;
	Right = Right.GetSafeNormal();
	// Signed bearing error: +ve => waypoint to starboard => helm to starboard.
	const double BearingError = FVector::DotProduct(ToGoalDir, Right);
	SetRudderInput(float(FMath::Clamp(BearingError * double(AITurnGain), -1.0, 1.0)));
}

void APharaonEnemyShip::UpdateSail(float DeltaSeconds)
{
	// Steer first so the base consumes this step's inputs...
	RunAISteering();
	Super::UpdateSail(DeltaSeconds); // applies sail/rudder, ticks the reload clocks

	// ...then engage: FireBroadside self-gates on reload + ammo, so requesting it
	// every step just fires as fast as the crews can reload.
	const int32 Side = GetEngagementSide();
	if (Side != 0)
	{
		const int32 Fired = FireBroadside(Side);
		if (Fired > 0)
		{
			UE_LOG(LogPharaon, Log, TEXT("HOSTILE MAN-O-WAR: %s BROADSIDE AT THE MONTE CRISTO (%d GUNS)"),
				Side > 0 ? TEXT("STARBOARD") : TEXT("PORT"), Fired);
		}
	}
}
