// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DJointComponent.h"
#include "Box3DRevoluteJointComponent.generated.h"

/**
 * Hinge joint: the two connected bodies may rotate freely about this
 * component's local Z axis, anchored at its origin, and are otherwise pinned
 * together. Orient the component so its Z axis is the hinge axis.
 *
 * Optional angle limits stop the swing (e.g. a door that opens 0..90 degrees).
 * Angles are in DEGREES about the hinge axis, in UE convention (the component
 * handles the UE<->Box3D handedness sign flip internally). A motor is not yet
 * exposed.
 */
UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DRevoluteJointComponent : public UBox3DJointComponent
{
	GENERATED_BODY()

public:
	/** Clamp the hinge to [LowerAngle, UpperAngle] (e.g. a door stop). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	bool bEnableLimit = false;

	/** Lower swing limit in degrees (relative to the pose at play start), used when bEnableLimit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (EditCondition = "bEnableLimit", ClampMin = "-179", ClampMax = "179"))
	float LowerAngle = 0.0f;

	/** Upper swing limit in degrees, used when bEnableLimit. Must be >= LowerAngle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (EditCondition = "bEnableLimit", ClampMin = "-179", ClampMax = "179"))
	float UpperAngle = 90.0f;

	/** Current hinge angle in degrees (0 while the joint hasn't formed). */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	float GetCurrentAngleDegrees() const;

protected:
	virtual b3JointId CreateBox3DJoint(b3WorldId World, b3BodyId BodyA, b3BodyId BodyB,
		const b3Transform& FrameA, const b3Transform& FrameB) override;
};
