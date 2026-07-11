// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Box3DHitTestListener.generated.h"

/**
 * Test-only sink for UBox3DBodyComponent::OnBox3DHit. Dynamic multicast
 * delegates can only bind to a UFUNCTION on a UObject, so this lives in a
 * header for UHT to generate the delegate glue. Mirrors
 * UBox3DContactTestListener's pattern. Used by Box3DCombatTest's hit-event
 * dispatch test.
 */
UCLASS()
class UBox3DHitTestListener : public UObject
{
	GENERATED_BODY()

public:
	int32 HitCount = 0;

	UPROPERTY()
	TObjectPtr<AActor> LastOtherActor = nullptr;

	FVector LastImpactPoint = FVector::ZeroVector;
	FVector LastImpactNormal = FVector::ZeroVector;
	float LastApproachSpeedCmS = 0.0f;

	UFUNCTION()
	void OnHit(AActor* OtherActor, FVector ImpactPoint, FVector ImpactNormal, float ApproachSpeedCmS)
	{
		++HitCount;
		LastOtherActor = OtherActor;
		LastImpactPoint = ImpactPoint;
		LastImpactNormal = ImpactNormal;
		LastApproachSpeedCmS = ApproachSpeedCmS;
	}
};
