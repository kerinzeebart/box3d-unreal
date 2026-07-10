// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DJointComponent.h"
#include "Box3DDistanceJointComponent.generated.h"

/**
 * Distance joint: holds the straight-line distance between an attachment point
 * on each connected body. Configurable as a rigid rod, a soft spring, a
 * length-limited cable, or a powered winch (motor).
 *
 * Anchor convention (differs from the single-pivot revolute joint): a distance
 * joint has TWO distinct attachment points, one per body. This component's world
 * origin is the attachment point on body A (the owner's body); the attachment
 * point on body B (ConnectedActor's body) is that body's origin. The joint keeps
 * the distance between those two points at RestLength. Place the component at the
 * winch/cable mount on the owner; the other end fastens to the target body's
 * center.
 *
 * Box3D contract (verified in src/distance_joint.c): the spring/limit/motor
 * solver only runs when the joint is SOFT (spring enabled). A rigid joint
 * (no spring) holds RestLength exactly and IGNORES the limit and motor. This
 * component therefore enables the soft branch whenever spring, limit, OR motor
 * is requested; when only the limit/motor are wanted the spring stiffness is
 * left at 0 so no springiness is added — the limit and motor still act.
 *
 * Units are UE-facing: lengths in cm, MotorSpeed in cm/s (the rate of change of
 * cable length: negative reels IN / shortens, positive pays OUT), forces in
 * Newtons. All conversions go through Box3DMath.
 */
UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DDistanceJointComponent : public UBox3DJointComponent
{
	GENERATED_BODY()

public:
	/** Rest length in cm the joint holds the two anchors at. 0 = derive from the
	 *  initial anchor separation at creation (the natural cable length). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (ClampMin = "0"))
	float RestLength = 0.0f;

	/** Behave like a spring toward RestLength instead of a rigid rod. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	bool bEnableSpring = false;

	/** Spring stiffness in Hertz (cycles/sec). Higher = stiffer (sags less). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (EditCondition = "bEnableSpring", ClampMin = "0"))
	float SpringHertz = 2.0f;

	/** Spring damping ratio (non-dimensional; ~1 is critically damped). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (EditCondition = "bEnableSpring", ClampMin = "0"))
	float SpringDampingRatio = 0.5f;

	/** Clamp the length to [MinLength, MaxLength] (a cable that can't stretch past
	 *  MaxLength or compress below MinLength). Requires the soft solver. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	bool bEnableLimit = false;

	/** Minimum length in cm, used when bEnableLimit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (EditCondition = "bEnableLimit", ClampMin = "0"))
	float MinLength = 0.0f;

	/** Maximum length in cm, used when bEnableLimit. Must be >= MinLength. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (EditCondition = "bEnableLimit", ClampMin = "0"))
	float MaxLength = 100.0f;

	/** Drive the cable length with a motor (a powered winch). Reels toward the
	 *  MinLength limit when MotorSpeed is negative. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	bool bEnableMotor = false;

	/** Maximum motor force in Newtons (how much weight the winch can lift). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (EditCondition = "bEnableMotor", ClampMin = "0"))
	float MaxMotorForce = 1000.0f;

	/** Desired rate of change of cable length in cm/s: negative reels IN
	 *  (shortens), positive pays OUT (lengthens). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D", meta = (EditCondition = "bEnableMotor"))
	float MotorSpeed = 0.0f;

	/** Current distance between the two anchors, in cm (0 while the joint hasn't
	 *  formed). */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	float GetCurrentLength() const;

	/** Live motor speed control in cm/s (negative reels in). No-op if unformed. */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	void SetMotorSpeed(float NewMotorSpeedCmS);

	/** Turn the winch motor on/off at runtime. */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	void SetMotorEnabled(bool bEnabled);

	/** Set the maximum motor force in Newtons at runtime. */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	void SetMaxMotorForce(float NewMaxForceN);

	/** Set the rest / rigid length in cm at runtime. */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	void SetLength(float NewLengthCm);

protected:
	virtual b3JointId CreateBox3DJoint(b3WorldId World, b3BodyId BodyA, b3BodyId BodyB,
		const b3Transform& FrameA, const b3Transform& FrameB) override;
};
