#include "Box3DRevoluteJointComponent.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

b3JointId UBox3DRevoluteJointComponent::CreateBox3DJoint(b3WorldId World, b3BodyId BodyA, b3BodyId BodyB,
	const b3Transform& FrameA, const b3Transform& FrameB)
{
	b3RevoluteJointDef Def = b3DefaultRevoluteJointDef();
	FillJointBase(Def.base, BodyA, BodyB, FrameA, FrameB);
	return b3CreateRevoluteJoint(World, &Def);
}
