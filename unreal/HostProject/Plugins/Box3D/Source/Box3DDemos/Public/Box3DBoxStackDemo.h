// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DSampleActor.h"
#include "Box3DBoxStackDemo.generated.h"

/**
 * Port of Stacking / "Box Stack" (samples/sample_stacking.cpp): a single tall
 * tower of one-meter cubes. Tests stacking stability of the solver.
 * (Upstream sets rollingResistance 0.1 per shape; not yet exposed on the
 * instanced path, which slightly loosens the tallest stacks.)
 */
UCLASS()
class BOX3DDEMOS_API ABox3DBoxStackDemo : public ABox3DSampleActor
{
	GENERATED_BODY()

public:
	ABox3DBoxStackDemo();

	UPROPERTY(EditAnywhere, Category = "Box3D", meta = (ClampMin = "1", ClampMax = "80"))
	int32 BoxCount = 40;

protected:
	virtual void BuildScene() override;
};
