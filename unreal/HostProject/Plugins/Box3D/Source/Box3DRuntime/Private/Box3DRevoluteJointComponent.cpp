// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DRevoluteJointComponent.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

b3JointId UBox3DRevoluteJointComponent::CreateBox3DJoint(b3WorldId World, b3BodyId BodyA, b3BodyId BodyB,
	const b3Transform& FrameA, const b3Transform& FrameB)
{
	b3RevoluteJointDef Def = b3DefaultRevoluteJointDef();
	FillJointBase(Def.base, BodyA, BodyB, FrameA, FrameB);

	if (bEnableLimit)
	{
		Def.enableLimit = true;
		// Box3D's revolute angle is (bodyB - bodyA). With the joint on the moving
		// body (bodyA) connected to a fixed frame (bodyB), the Y-mirror sign on
		// the body rotation cancels against that subtraction, so the Box3D joint
		// angle equals the driven body's UE yaw directly — the limit range is the
		// UE degrees as-is. (Verified by the Box3D.Joints.RevoluteLimit test,
		// which fails with any sign flip.)
		Def.lowerAngle = FMath::DegreesToRadians(LowerAngle);
		Def.upperAngle = FMath::DegreesToRadians(UpperAngle);
	}

	return b3CreateRevoluteJoint(World, &Def);
}

float UBox3DRevoluteJointComponent::GetCurrentAngleDegrees() const
{
	return HasValidJoint() ? FMath::RadiansToDegrees(b3RevoluteJoint_GetAngle(GetJointId())) : 0.0f;
}
