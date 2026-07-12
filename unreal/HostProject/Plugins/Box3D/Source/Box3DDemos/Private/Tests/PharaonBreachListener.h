// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "PharaonBreachListener.generated.h"

/**
 * Test-only sink for APharaonShipPawn::OnHullBreached. Dynamic multicast
 * delegates can only bind to a UFUNCTION on a UObject, so this lives in a
 * header for UHT to generate the delegate glue. Used by the
 * Box3D.Pharaon.ProjectileBreachesHull test.
 */
UCLASS()
class UPharaonBreachListener : public UObject
{
	GENERATED_BODY()

public:
	int32 BreachEvents = 0;
	FVector LastWorldPoint = FVector::ZeroVector;
	int32 LastTier = 0;
	bool bLastBelowWaterline = false;

	UFUNCTION()
	void OnBreach(FVector WorldPoint, int32 Tier, bool bBelowWaterline)
	{
		++BreachEvents;
		LastWorldPoint = WorldPoint;
		LastTier = Tier;
		bLastBelowWaterline = bBelowWaterline;
	}
};

/**
 * Test-only sink for UBox3DFloodingComponent::OnSinkingStateChanged. Records
 * whether the hull has crossed into the sinking state and how many times the
 * state flipped. Used by Box3D.Pharaon.EnemyShipSinksAfterBroadsides.
 */
UCLASS()
class UPharaonSinkListener : public UObject
{
	GENERATED_BODY()

public:
	bool bSinking = false;
	int32 StateChanges = 0;

	UFUNCTION()
	void OnSinkStateChanged(bool bInSinking)
	{
		bSinking = bInSinking;
		++StateChanges;
	}
};
