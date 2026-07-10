// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/id.h"
#include "box3d/types.h"
THIRD_PARTY_INCLUDES_END

#include "Box3DJointComponent.generated.h"

class UBox3DBodyComponent;
class UBox3DWorldSubsystem;

/**
 * Base class for a Box3D joint connecting two bodies. The joint connects the
 * body on THIS component's owner (body A) to the body on ConnectedActor (body
 * B). This component's world transform is the joint frame: its origin is the
 * anchor/pivot and its local axes orient the joint (the local Z axis is the
 * primary joint axis — e.g. the hinge axis for a revolute joint), matching
 * Box3D's frame convention. The frame is expressed in each body's local space
 * (measured from the body origin) via Box3DMath.
 *
 * Bodies are created in their component's BeginPlay with no guaranteed order,
 * so the joint is created as soon as both bodies are valid: attempted in
 * BeginPlay, and retried after each step until it succeeds (then it stops
 * retrying). Destroyed in EndPlay. Joint APIs are never called mid-step.
 */
UCLASS(Abstract, ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DJointComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	/** The other body to connect to. Its actor must have a UBox3DBodyComponent.
	 *  Connect to a Static body to pin to the world. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	TObjectPtr<AActor> ConnectedActor;

	/** Whether the two connected bodies collide with each other. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D")
	bool bCollideConnected = false;

	b3JointId GetJointId() const { return JointId; }
	bool HasValidJoint() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/**
	 * Create the concrete joint on World connecting BodyA/BodyB. FrameA/FrameB
	 * are this component's frame in each body's local space (Box3D units). Fill a
	 * b3<Type>JointDef from b3Default<Type>JointDef(), copy the base fields, set
	 * type-specific properties, and return the new joint id (or b3_nullJointId).
	 */
	virtual b3JointId CreateBox3DJoint(b3WorldId World, b3BodyId BodyA, b3BodyId BodyB,
		const b3Transform& FrameA, const b3Transform& FrameB) PURE_VIRTUAL(UBox3DJointComponent::CreateBox3DJoint, return b3_nullJointId;);

	/** Copy the base fields this component owns (bodies, frames, collide flag)
	 *  onto a def's base — call from CreateBox3DJoint implementations. */
	void FillJointBase(b3JointDef& Base, b3BodyId BodyA, b3BodyId BodyB,
		const b3Transform& FrameA, const b3Transform& FrameB) const;

private:
	void TryCreateJoint();
	void HandlePostStep(UBox3DWorldSubsystem& InSubsystem, int64 StepIndex);
	static UBox3DBodyComponent* FindBody(AActor* Actor);

	b3JointId JointId = b3_nullJointId;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DWorldSubsystem> Subsystem;

	FDelegateHandle PostStepHandle;
};
