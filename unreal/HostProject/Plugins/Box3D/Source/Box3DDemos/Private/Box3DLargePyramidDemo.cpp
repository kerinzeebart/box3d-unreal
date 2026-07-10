// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DLargePyramidDemo.h"

ABox3DLargePyramidDemo::ABox3DLargePyramidDemo()
{
	GroundHalfExtent = FVector(40000.0, 40000.0, 100.0); // 400 m slab like the benchmark
}

void ABox3DLargePyramidDemo::BuildScene()
{
	// Upstream: h=0.5 m cubes, y=(2i+1)h, x=(i+1)h + 2(j-i)h - h*baseCount.
	// Sample y-up -> UE Z; density 100 as upstream.
	const double H = 50.0; // cm

	for (int32 i = 0; i < BaseCount; ++i)
	{
		const double Z = (2.0 * i + 1.0) * H;
		for (int32 j = i; j < BaseCount; ++j)
		{
			const double X = (i + 1.0) * H + 2.0 * (j - i) * H - H * BaseCount;
			AddBox(FVector(X, 0.0, Z), FQuat::Identity, FVector(H, H, H), /*Density*/ 100.0f);
		}
	}
}
