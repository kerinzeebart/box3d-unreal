// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DShapeComponent.h"
#include "Box3DCapsuleShapeComponent.generated.h"

/**
 * Capsule collision shape. The capsule axis is the component's local Z; the two
 * hemisphere centers sit at +/- HalfHeight along it. Note this differs from
 * UCapsuleComponent's HalfHeight (which spans center to cap tip): total capsule
 * length here is 2 * HalfHeight + 2 * Radius.
 */
UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DCapsuleShapeComponent : public UBox3DShapeComponent
{
	GENERATED_BODY()

public:
	/** Hemisphere radius in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (ClampMin = "0.1"))
	float Radius = 25.0f;

	/** Center-to-hemisphere-center half length in cm (excludes the caps). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (ClampMin = "0"))
	float HalfHeight = 50.0f;

	virtual void CreateBox3DShapes(UBox3DBodyComponent* Body, b3BodyId BodyId) override;
};
