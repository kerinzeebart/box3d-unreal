// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DDominoesDemo.h"
#include "Box3DInstancedBodiesComponent.h"
#include "Box3DMath.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

ABox3DDominoesDemo::ABox3DDominoesDemo()
{
	GroundHalfExtent = FVector(8000.0, 8000.0, 100.0); // 80 m slab like upstream
}

void ABox3DDominoesDemo::BuildScene()
{
	for (int32 Ring = 0; Ring < RingCount; ++Ring)
	{
		CreateRing(7.0 + 1.1 * Ring);
	}
}

void ABox3DDominoesDemo::CreateRing(double RadiusMeters)
{
	// Upstream domino: half extents (0.2, 0.8, 0.05) m in x/y-up/z; UE mapping
	// gives (radial 20, thin 5, tall 80) cm with local X pointing outward.
	const FVector DominoHalf(20.0, 5.0, 80.0);

	for (double Alpha = 0.0; Alpha <= 360.0; Alpha += 2.0)
	{
		const double Rad = FMath::DegreesToRadians(Alpha);
		const FVector Normal(FMath::Cos(Rad), FMath::Sin(Rad), 0.0);

		// Upstream shrinks the radius by alpha/630 m over the ring, forming a
		// spiral that hands the chain to the next ring.
		FVector Pos = Normal * (RadiusMeters * 100.0) + FVector(0, 0, 80.0);
		Pos -= (Alpha / 630.0) * 100.0 * Normal;

		const FQuat Yaw(FVector::UpVector, Rad);
		const int32 Index = AddBox(Pos, Yaw, DominoHalf);

		if (Alpha == 0.0 && !IsPreviewBuild())
		{
			// Tangential shove on the first domino, applied at its top edge.
			// 25 N*s upstream = 2500 in UE's kg*cm/s (ToB3Vector rescales).
			const b3BodyId BodyId = GetBodyIdAt(Index);
			b3Body_ApplyLinearImpulse(BodyId,
				Box3DMath::ToB3Vector(FVector(0.0, 2500.0, 0.0)),
				Box3DMath::ToB3Pos(GetActorLocation() + Pos + FVector(0, 0, 80.0)),
				/*wake*/ true);
		}
	}
}
