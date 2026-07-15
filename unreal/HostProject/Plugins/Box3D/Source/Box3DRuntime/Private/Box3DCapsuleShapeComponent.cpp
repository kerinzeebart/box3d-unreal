// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DCapsuleShapeComponent.h"
#include "Box3DMath.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

void UBox3DCapsuleShapeComponent::CreateBox3DShapes(UBox3DBodyComponent* Body, b3BodyId BodyId)
{
	const b3ShapeDef Def = MakeShapeDef();

	// The two hemisphere centers absorb the local rotation, so only points and
	// the radius cross the conversion boundary (a capsule is mirror-symmetric).
	const FTransform Local = GetShapeLocalTransform();
	const FVector Axis = Local.GetRotation().GetAxisZ();
	const b3Capsule Capsule = {
		Box3DMath::ToB3Vector(Local.GetLocation() - Axis * HalfHeight),
		Box3DMath::ToB3Vector(Local.GetLocation() + Axis * HalfHeight),
		float(Radius * Box3DMath::UEToMeters)
	};
	TrackBox3DShape(b3CreateCapsuleShape(BodyId, &Def, &Capsule));
}
