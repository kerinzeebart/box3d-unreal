// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DBoxShapeComponent.h"
#include "Box3DMath.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

void UBox3DBoxShapeComponent::CreateBox3DShapes(UBox3DBodyComponent* Body, b3BodyId BodyId)
{
	const b3ShapeDef Def = MakeShapeDef();
	// Mirroring flips handedness but a box is mirror-symmetric, so only the
	// extents need converting; the local offset transform carries the rest.
	const b3Vec3 Extent = Box3DMath::ToB3Extent(HalfExtent);
	const b3BoxHull Hull = b3MakeBoxHull(Extent.x, Extent.y, Extent.z);

	const FTransform Local = GetShapeLocalTransform();
	if (Local.Equals(FTransform::Identity, 1e-6))
	{
		TrackBox3DShape(b3CreateHullShape(BodyId, &Def, &Hull.base));
	}
	else
	{
		TrackBox3DShape(b3CreateTransformedHullShape(BodyId, &Def, &Hull.base,
			Box3DMath::ToB3LocalTransform(Local), b3Vec3{ 1.0f, 1.0f, 1.0f }));
	}
}
