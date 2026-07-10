// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DBoxStackDemo.h"

ABox3DBoxStackDemo::ABox3DBoxStackDemo()
{
	GroundHalfExtent = FVector(4000.0, 4000.0, 100.0); // 40 m slab like upstream
}

void ABox3DBoxStackDemo::BuildScene()
{
	// Upstream: a=0.5 m cubes at y = 1.5a + 2.5a*i (deliberate initial gaps).
	const double A = 50.0; // cm

	for (int32 i = 0; i < BoxCount; ++i)
	{
		AddBox(FVector(0.0, 0.0, 1.5 * A + 2.5 * A * i), FQuat::Identity, FVector(A, A, A));
	}
}
