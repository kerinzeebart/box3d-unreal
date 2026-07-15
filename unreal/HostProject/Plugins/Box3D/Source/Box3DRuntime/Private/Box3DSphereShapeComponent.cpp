// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DSphereShapeComponent.h"
#include "Box3DMath.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

void UBox3DSphereShapeComponent::CreateBox3DShapes(UBox3DBodyComponent* Body, b3BodyId BodyId)
{
	const b3ShapeDef Def = MakeShapeDef();
	const b3Sphere Sphere = {
		Box3DMath::ToB3Vector(GetShapeLocalTransform().GetLocation()),
		float(Radius * Box3DMath::UEToMeters)
	};
	TrackBox3DShape(b3CreateSphereShape(BodyId, &Def, &Sphere));
}
