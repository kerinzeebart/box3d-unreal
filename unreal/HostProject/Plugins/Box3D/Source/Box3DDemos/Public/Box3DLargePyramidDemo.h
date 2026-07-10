// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DSampleActor.h"
#include "Box3DLargePyramidDemo.generated.h"

/**
 * Port of Benchmark / "Large Pyramid" (shared/benchmarks.c CreateLargePyramid):
 * a 2D pyramid of 1 m cubes, BaseCount*(BaseCount+1)/2 bodies. BaseCount 90
 * matches the upstream benchmark (4095 bodies) and is the plugin's 5k-body
 * performance scene.
 */
UCLASS()
class BOX3DDEMOS_API ABox3DLargePyramidDemo : public ABox3DSampleActor
{
	GENERATED_BODY()

public:
	ABox3DLargePyramidDemo();

	UPROPERTY(EditAnywhere, Category = "Box3D", meta = (ClampMin = "1", ClampMax = "150"))
	int32 BaseCount = 90;

protected:
	virtual void BuildScene() override;
};
