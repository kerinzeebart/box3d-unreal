// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DSampleActor.h"
#include "Box3DFallingBoxesDemo.generated.h"

/**
 * Port of Benchmark / "Falling Boxes" (samples/sample_benchmark.cpp): LayerCount
 * layers of 8x8 one-meter cubes raining onto the ground. Upstream default is
 * 50 layers (3200 bodies).
 */
UCLASS()
class BOX3DDEMOS_API ABox3DFallingBoxesDemo : public ABox3DSampleActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Box3D", meta = (ClampMin = "1", ClampMax = "100"))
	int32 LayerCount = 50;

protected:
	virtual void BuildScene() override;
};
