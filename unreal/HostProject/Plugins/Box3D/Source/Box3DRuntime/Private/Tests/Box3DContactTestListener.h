// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Box3DContactTestListener.generated.h"

/**
 * Test-only sink for UBox3DBodyComponent::OnBox3DContactBegin/End. Dynamic
 * multicast delegates can only bind to a UFUNCTION on a UObject, so this lives
 * in a header for UHT to generate the delegate glue. Used by
 * Box3DBlueprintApiTest's contact test.
 */
UCLASS()
class UBox3DContactTestListener : public UObject
{
	GENERATED_BODY()

public:
	int32 BeginCount = 0;
	int32 EndCount = 0;

	UPROPERTY()
	TObjectPtr<AActor> LastBeginOtherActor = nullptr;

	// Whether the most recent OnEnd carried a non-null OtherActor. Distinguishes
	// "no end fired" from "end fired with a null peer" (peer destroyed mid-contact).
	bool bLastEndOtherActorValid = false;

	UPROPERTY()
	TObjectPtr<AActor> LastEndOtherActor = nullptr;

	UFUNCTION()
	void OnBegin(AActor* OtherActor, USceneComponent* OtherComponent)
	{
		++BeginCount;
		LastBeginOtherActor = OtherActor;
	}

	UFUNCTION()
	void OnEnd(AActor* OtherActor, USceneComponent* OtherComponent)
	{
		++EndCount;
		LastEndOtherActor = OtherActor;
		bLastEndOtherActorValid = (OtherActor != nullptr);
	}
};
