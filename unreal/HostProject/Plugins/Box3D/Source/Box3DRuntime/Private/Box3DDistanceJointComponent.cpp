// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DDistanceJointComponent.h"
#include "Box3DMath.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
#include "box3d/math_functions.h"
THIRD_PARTY_INCLUDES_END

b3JointId UBox3DDistanceJointComponent::CreateBox3DJoint(b3WorldId World, b3BodyId BodyA, b3BodyId BodyB,
	const b3Transform& FrameA, const b3Transform& FrameB)
{
	b3DistanceJointDef Def = b3DefaultDistanceJointDef();

	// Anchor convention: use FrameA (this component's origin in body A's local
	// space) as the attachment point on body A, and body B's ORIGIN (identity
	// frame) as the attachment point on body B. The base-class FrameB collapses
	// both anchors onto the same world point, which is right for a single-pivot
	// joint but degenerate (length 0) for a distance joint — override it here.
	FillJointBase(Def.base, BodyA, BodyB, FrameA, b3Transform_identity);

	// The soft solver (spring force + limit + motor) runs only when the spring is
	// enabled; a rigid joint ignores the limit and motor. Enable the soft branch
	// whenever any of them is requested, and keep stiffness at 0 unless the user
	// actually asked for a spring so the limit/motor act without added springiness.
	const bool bWantSoft = bEnableSpring || bEnableLimit || bEnableMotor;
	Def.enableSpring = bWantSoft;
	Def.hertz = bEnableSpring ? SpringHertz : 0.0f;
	Def.dampingRatio = SpringDampingRatio;

	Def.enableLimit = bEnableLimit;
	if (bEnableLimit)
	{
		Def.minLength = Box3DMath::ToB3Length(MinLength);
		Def.maxLength = Box3DMath::ToB3Length(MaxLength);
	}

	Def.enableMotor = bEnableMotor;
	if (bEnableMotor)
	{
		Def.maxMotorForce = MaxMotorForce;                             // Newtons on both sides
		Def.motorSpeed = Box3DMath::ToB3Speed(MotorSpeed);
	}

	if (RestLength > 0.0f)
	{
		Def.length = Box3DMath::ToB3Length(RestLength);
	}

	const b3JointId Joint = b3CreateDistanceJoint(World, &Def);

	// RestLength == 0: derive the rest length from the current anchor separation.
	// GetCurrentLength reads the live body transforms, so it is valid immediately
	// after creation (before any step).
	if (b3Joint_IsValid(Joint) && RestLength <= 0.0f)
	{
		b3DistanceJoint_SetLength(Joint, b3DistanceJoint_GetCurrentLength(Joint));
	}

	return Joint;
}

float UBox3DDistanceJointComponent::GetCurrentLength() const
{
	return HasValidJoint() ? Box3DMath::ToUELength(b3DistanceJoint_GetCurrentLength(GetJointId())) : 0.0f;
}

void UBox3DDistanceJointComponent::SetMotorSpeed(float NewMotorSpeedCmS)
{
	MotorSpeed = NewMotorSpeedCmS;
	if (HasValidJoint())
	{
		b3DistanceJoint_SetMotorSpeed(GetJointId(), Box3DMath::ToB3Speed(NewMotorSpeedCmS));
	}
}

void UBox3DDistanceJointComponent::SetMotorEnabled(bool bEnabled)
{
	bEnableMotor = bEnabled;
	if (HasValidJoint())
	{
		b3DistanceJoint_EnableMotor(GetJointId(), bEnabled);
	}
}

void UBox3DDistanceJointComponent::SetMaxMotorForce(float NewMaxForceN)
{
	MaxMotorForce = NewMaxForceN;
	if (HasValidJoint())
	{
		b3DistanceJoint_SetMaxMotorForce(GetJointId(), NewMaxForceN);
	}
}

void UBox3DDistanceJointComponent::SetLength(float NewLengthCm)
{
	RestLength = NewLengthCm;
	if (HasValidJoint())
	{
		b3DistanceJoint_SetLength(GetJointId(), Box3DMath::ToB3Length(NewLengthCm));
	}
}
