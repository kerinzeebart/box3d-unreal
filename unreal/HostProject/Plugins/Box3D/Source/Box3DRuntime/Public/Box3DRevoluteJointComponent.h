#pragma once

#include "CoreMinimal.h"
#include "Box3DJointComponent.h"
#include "Box3DRevoluteJointComponent.generated.h"

/**
 * Hinge joint: the two connected bodies may rotate freely about this
 * component's local Z axis, anchored at its origin, and are otherwise pinned
 * together. Orient the component so its Z axis is the hinge axis.
 *
 * v1 is the pure hinge constraint. Angle limits and a motor are planned as a
 * follow-up (the angle sign needs its own handedness test across the UE<->Box3D
 * mirror before it is exposed).
 */
UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DRevoluteJointComponent : public UBox3DJointComponent
{
	GENERATED_BODY()

protected:
	virtual b3JointId CreateBox3DJoint(b3WorldId World, b3BodyId BodyA, b3BodyId BodyB,
		const b3Transform& FrameA, const b3Transform& FrameB) override;
};
