// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DShapeComponent.h"
#include "Box3DSphereShapeComponent.generated.h"

UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DSphereShapeComponent : public UBox3DShapeComponent
{
	GENERATED_BODY()

public:
	/** Sphere radius in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (ClampMin = "0.1"))
	float Radius = 50.0f;

	virtual void CreateBox3DShapes(UBox3DBodyComponent* Body, b3BodyId BodyId) override;
};
