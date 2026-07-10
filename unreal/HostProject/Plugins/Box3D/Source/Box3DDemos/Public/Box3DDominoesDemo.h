// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DSampleActor.h"
#include "Box3DDominoesDemo.generated.h"

/**
 * Port of Stacking / "Dominoes" (samples/sample_stacking.cpp): concentric
 * rings of dominoes (181 per ring); the innermost ring's first domino gets a
 * tangential impulse and the chain reaction propagates outward through the
 * slowly tightening spiral. Upstream default is 30 rings (5430 dominoes).
 */
UCLASS()
class BOX3DDEMOS_API ABox3DDominoesDemo : public ABox3DSampleActor
{
	GENERATED_BODY()

public:
	ABox3DDominoesDemo();

	UPROPERTY(EditAnywhere, Category = "Box3D", meta = (ClampMin = "1", ClampMax = "40"))
	int32 RingCount = 30;

protected:
	virtual void BuildScene() override;

private:
	void CreateRing(double RadiusMeters);
};
