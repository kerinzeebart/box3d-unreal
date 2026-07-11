// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DShapeComponent.h"
#include "Box3DBodyComponent.h"
#include "Box3DRuntimeLog.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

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
