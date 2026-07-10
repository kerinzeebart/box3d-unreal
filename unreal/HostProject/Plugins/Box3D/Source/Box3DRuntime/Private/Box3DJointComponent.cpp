// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DJointComponent.h"
#include "Box3DBodyComponent.h"
#include "Box3DMath.h"
#include "Box3DRuntimeLog.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

bool UBox3DJointComponent::HasValidJoint() const
{
	return b3Joint_IsValid(JointId);
}

UBox3DBodyComponent* UBox3DJointComponent::FindBody(AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UBox3DBodyComponent>() : nullptr;
}

void UBox3DJointComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!EnsureSubsystem())
	{
		return;
	}
	if (!ConnectedActor)
	{
		UE_LOG(LogBox3D, Warning, TEXT("%s: no ConnectedActor set; joint not created"), *GetPathName());
		return;
	}

	TryCreateJoint();
	// A connected body may not exist yet (component BeginPlay order); retry after
	// each step until both bodies are ready.
	StartRetryIfNeeded();
}

void UBox3DJointComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Subsystem && PostStepHandle.IsValid())
	{
		Subsystem->OnPostStep.Remove(PostStepHandle);
		PostStepHandle.Reset();
	}
	DestroyJoint();
	Super::EndPlay(EndPlayReason);
}

bool UBox3DJointComponent::AttachTo(AActor* InConnectedActor)
{
	if (!InConnectedActor || !EnsureSubsystem())
	{
		return false;
	}

	// Drop any existing joint (and its pending retry) before re-targeting.
	DestroyJoint();
	if (Subsystem && PostStepHandle.IsValid())
	{
		Subsystem->OnPostStep.Remove(PostStepHandle);
		PostStepHandle.Reset();
	}

	ConnectedActor = InConnectedActor;
	TryCreateJoint();
	StartRetryIfNeeded();

	// Formed now, or pending until the target body appears.
	return HasValidJoint() || PostStepHandle.IsValid();
}

void UBox3DJointComponent::Detach()
{
	if (Subsystem && PostStepHandle.IsValid())
	{
		Subsystem->OnPostStep.Remove(PostStepHandle);
		PostStepHandle.Reset();
	}
	DestroyJoint();
	ConnectedActor = nullptr;
}

bool UBox3DJointComponent::EnsureSubsystem()
{
	if (!Subsystem)
	{
		Subsystem = GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
	}
	return Subsystem != nullptr;
}

void UBox3DJointComponent::StartRetryIfNeeded()
{
	if (!HasValidJoint() && Subsystem && ConnectedActor && !PostStepHandle.IsValid())
	{
		PostStepHandle = Subsystem->OnPostStep.AddUObject(this, &UBox3DJointComponent::HandlePostStep);
	}
}

void UBox3DJointComponent::DestroyJoint()
{
	if (b3Joint_IsValid(JointId))
	{
		checkf(!Subsystem || !Subsystem->IsStepping(), TEXT("Cannot destroy a Box3D joint during a simulation step"));
		b3DestroyJoint(JointId, /*wakeAttached*/ true);
	}
	JointId = b3_nullJointId;
}

void UBox3DJointComponent::HandlePostStep(UBox3DWorldSubsystem& InSubsystem, int64 StepIndex)
{
	TryCreateJoint();
	if (HasValidJoint() && PostStepHandle.IsValid())
	{
		InSubsystem.OnPostStep.Remove(PostStepHandle);
		PostStepHandle.Reset();
	}
}

void UBox3DJointComponent::TryCreateJoint()
{
	if (HasValidJoint() || !Subsystem)
	{
		return;
	}
	checkf(!Subsystem->IsStepping(), TEXT("Cannot create a Box3D joint during a simulation step"));

	UBox3DBodyComponent* BodyA = FindBody(GetOwner());
	UBox3DBodyComponent* BodyB = FindBody(ConnectedActor);
	if (!BodyA || !BodyA->HasValidBody() || !BodyB || !BodyB->HasValidBody())
	{
		return; // not ready; retried after the next step
	}

	// This component's frame expressed in each body's local space (from the body
	// origin, which is the driven component's world transform).
	// Box3D bodies are unit-scale (an actor's scale is baked into the shape
	// geometry, not the body transform), so the joint frame must be measured in
	// the body's UNSCALED local space. Strip scale from each body frame before
	// taking the relative transform, or GetRelativeTransform() divides the
	// anchor offset by the actor's scale and the pivot lands in the wrong place
	// on any scaled actor (e.g. a door).
	const FTransform JointWorld = GetComponentTransform();
	FTransform FrameOfA = BodyA->GetBodyFrameTransform();
	FTransform FrameOfB = BodyB->GetBodyFrameTransform();
	FrameOfA.SetScale3D(FVector::OneVector);
	FrameOfB.SetScale3D(FVector::OneVector);
	const b3Transform FrameA = Box3DMath::ToB3LocalTransform(JointWorld.GetRelativeTransform(FrameOfA));
	const b3Transform FrameB = Box3DMath::ToB3LocalTransform(JointWorld.GetRelativeTransform(FrameOfB));

	JointId = CreateBox3DJoint(Subsystem->GetBox3DWorldId(), BodyA->GetBodyId(), BodyB->GetBodyId(), FrameA, FrameB);
	if (b3Joint_IsValid(JointId))
	{
		UE_LOG(LogBox3D, Log, TEXT("%s: created joint between %s and %s"), *GetPathName(),
			*BodyA->GetPathName(), *BodyB->GetPathName());
	}
}

void UBox3DJointComponent::FillJointBase(b3JointDef& Base, b3BodyId BodyA, b3BodyId BodyB,
	const b3Transform& FrameA, const b3Transform& FrameB) const
{
	Base.bodyIdA = BodyA;
	Base.bodyIdB = BodyB;
	Base.localFrameA = FrameA;
	Base.localFrameB = FrameB;
	Base.collideConnected = bCollideConnected;
}
