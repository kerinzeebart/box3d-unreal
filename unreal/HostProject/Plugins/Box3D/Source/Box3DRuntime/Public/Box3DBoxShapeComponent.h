// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DShapeComponent.h"
#include "Box3DBoxShapeComponent.generated.h"

UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DBoxShapeComponent : public UBox3DShapeComponent
{
	GENERATED_BODY()

public:
	/** Box half extents in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (ClampMin = "0.1"))
	FVector HalfExtent = FVector(50.0, 50.0, 50.0);

	virtual void CreateBox3DShapes(UBox3DBodyComponent* Body, b3BodyId BodyId) override;
};
