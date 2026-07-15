// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DShapeComponent.h"
#include "Box3DBodyComponent.h"
#include "Box3DRuntimeLog.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

b3ShapeId UBox3DShapeComponent::GetBox3DShapeId() const
{
	return ShapeIds.Num() == 1 ? ShapeIds[0] : b3_nullShapeId;
}

void UBox3DShapeComponent::OnRegister()
{
	Super::OnRegister();

	// Find the closest UBox3DBodyComponent up the attachment chain and add
	// ourselves. If the body registers later, it collects child shapes itself.
	for (USceneComponent* Parent = GetAttachParent(); Parent; Parent = Parent->GetAttachParent())
	{
		if (UBox3DBodyComponent* Body = Cast<UBox3DBodyComponent>(Parent))
		{
			Body->AddShape(this);
			break;
		}
	}
}

void UBox3DShapeComponent::OnUnregister()
{
	if (OwningBody)
	{
		OwningBody->RemoveShape(this);
	}
	Super::OnUnregister();
}

void UBox3DShapeComponent::SetOwningBody(UBox3DBodyComponent* InOwningBody)
{
	checkf(!OwningBody || !InOwningBody || OwningBody == InOwningBody,
		TEXT("A Box3D shape component cannot belong to two bodies at once"));
	OwningBody = InOwningBody;
}

void UBox3DShapeComponent::TrackBox3DShape(b3ShapeId ShapeId)
{
	checkf(b3Shape_IsValid(ShapeId), TEXT("Box3D shape component failed to create a native shape"));
	ShapeIds.Add(ShapeId);
}

void UBox3DShapeComponent::DestroyBox3DShapes()
{
	for (const b3ShapeId ShapeId : ShapeIds)
	{
		if (b3Shape_IsValid(ShapeId))
		{
			b3DestroyShape(ShapeId, true);
		}
	}
	ShapeIds.Reset();
}

void UBox3DShapeComponent::ForgetBox3DShapes()
{
	ShapeIds.Reset();
}

b3ShapeDef UBox3DShapeComponent::MakeShapeDef() const
{
	b3ShapeDef Def = b3DefaultShapeDef();
	Def.density = Density;
	Def.baseMaterial.friction = Friction;
	Def.baseMaterial.restitution = Restitution;
	Def.enableContactEvents = bContactEvents;
	Def.enableHitEvents = bEnableHitEvents;
	return Def;
}

FTransform UBox3DShapeComponent::GetShapeLocalTransform() const
{
	if (!OwningBody)
	{
		return FTransform::Identity;
	}
	return GetComponentTransform().GetRelativeTransform(OwningBody->GetComponentTransform());
}
