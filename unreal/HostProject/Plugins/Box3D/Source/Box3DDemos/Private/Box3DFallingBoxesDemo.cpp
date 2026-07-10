// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DFallingBoxesDemo.h"

void ABox3DFallingBoxesDemo::BuildScene()
{
	// Upstream: a=0.5 m, position { -16a+4aj, 4ai+5a, -16a+4ak } (y-up).
	const double A = 50.0; // cm

	for (int32 i = 0; i < LayerCount; ++i)
	{
		for (int32 j = 0; j < 8; ++j)
		{
			for (int32 k = 0; k < 8; ++k)
			{
				const FVector Pos(
					-16.0 * A + 4.0 * A * j,
					-16.0 * A + 4.0 * A * k,
					4.0 * A * i + 5.0 * A);
				AddBox(Pos, FQuat::Identity, FVector(A, A, A));
			}
		}
	}
}
