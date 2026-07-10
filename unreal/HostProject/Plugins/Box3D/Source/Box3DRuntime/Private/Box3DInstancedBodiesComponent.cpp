// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DInstancedBodiesComponent.h"
#include "Box3DMath.h"
#include "Box3DRuntimeLog.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

UBox3DInstancedBodiesComponent::UBox3DInstancedBodiesComponent()
{
	Mobility = EComponentMobility::Movable;
	// Box3D owns the motion; UE physics/collision must stay out of the way.
	SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
}

bool UBox3DInstancedBodiesComponent::EnsureSubsystem()
{
	if (Subsystem)
	{
		return true;
	}
	Subsystem = GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return false;
	}
	SyncRenderHandle = Subsystem->OnSyncRender.AddUObject(this, &UBox3DInstancedBodiesComponent::FlushDirtyInstances);
	return true;
}

int32 UBox3DInstancedBodiesComponent::AddBox3DInstance(const FTransform& WorldTransform, EBox3DShapeKind ShapeKind,
	FVector Size, float Density, float Friction, float Restitution)
{
	if (!EnsureSubsystem())
	{
		UE_LOG(LogBox3D, Warning, TEXT("%s: no Box3D subsystem in world %s; instance not added"),
			*GetPathName(), GetWorld() ? *GetWorld()->GetName() : TEXT("<null>"));
		return INDEX_NONE;
	}
	checkf(!Subsystem->IsStepping(), TEXT("Cannot add Box3D instances during a simulation step"));

	const int32 InstanceIndex = AddInstance(WorldTransform, /*bWorldSpace*/ true);
	InstanceScales.Add(WorldTransform.GetScale3D());

	FBox3DBodyUserData& UserData = UserDatas[UserDatas.AddElement(FBox3DBodyUserData{ this, InstanceIndex })];

	b3BodyDef BodyDef = b3DefaultBodyDef();
	BodyDef.type = b3_dynamicBody;
	BodyDef.position = Box3DMath::ToB3Pos(WorldTransform.GetLocation());
	BodyDef.rotation = Box3DMath::ToB3Quat(WorldTransform.GetRotation());
	BodyDef.userData = &UserData;

	const b3BodyId BodyId = b3CreateBody(Subsystem->GetBox3DWorldId(), &BodyDef);
	BodyIds.Add(BodyId);

	b3ShapeDef ShapeDef = b3DefaultShapeDef();
	ShapeDef.density = Density;
	ShapeDef.baseMaterial.friction = Friction;
	ShapeDef.baseMaterial.restitution = Restitution;

	switch (ShapeKind)
	{
		case EBox3DShapeKind::Sphere:
		{
			const b3Sphere Sphere = { { 0.0f, 0.0f, 0.0f }, float(Size.X * Box3DMath::UEToMeters) };
			b3CreateSphereShape(BodyId, &ShapeDef, &Sphere);
			break;
		}
		case EBox3DShapeKind::Box:
		{
			// Mirroring flips handedness but a box is mirror-symmetric, so only
			// the extents need converting.
			const b3BoxHull Hull = b3MakeBoxHull(
				float(Size.X * Box3DMath::UEToMeters),
				float(Size.Y * Box3DMath::UEToMeters),
				float(Size.Z * Box3DMath::UEToMeters));
			b3CreateHullShape(BodyId, &ShapeDef, &Hull.base);
			break;
		}
	}

	return InstanceIndex;
}

void UBox3DInstancedBodiesComponent::OnBox3DBodyMoved(int32 InstanceIndex, const b3WorldTransform& NewTransform, bool /*bFellAsleep*/)
{
	FTransform Transform = Box3DMath::ToUETransform(NewTransform);
	Transform.SetScale3D(InstanceScales.IsValidIndex(InstanceIndex) ? InstanceScales[InstanceIndex] : FVector::OneVector);
	DirtyIndices.Add(InstanceIndex);
	DirtyTransforms.Add(MoveTemp(Transform));
}

void UBox3DInstancedBodiesComponent::FlushDirtyInstances(float /*Alpha*/)
{
	if (DirtyIndices.Num() == 0)
	{
		return;
	}

	// Dirty indices are sparse, so the contiguous BatchUpdateInstancesTransforms
	// overloads do not apply; update per index and dirty the render state once.
	for (int32 i = 0; i < DirtyIndices.Num(); ++i)
	{
		UpdateInstanceTransform(DirtyIndices[i], DirtyTransforms[i], /*bWorldSpace*/ true,
			/*bMarkRenderStateDirty*/ false, /*bTeleport*/ true);
	}
	DirtyIndices.Reset();
	DirtyTransforms.Reset();

	MarkRenderStateDirty();
}

void UBox3DInstancedBodiesComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DestroyAllBodies();
	Super::EndPlay(EndPlayReason);
}

void UBox3DInstancedBodiesComponent::DestroyAllBodies()
{
	if (Subsystem && SyncRenderHandle.IsValid())
	{
		Subsystem->OnSyncRender.Remove(SyncRenderHandle);
		SyncRenderHandle.Reset();
	}
	checkf(!Subsystem || !Subsystem->IsStepping(), TEXT("Cannot destroy Box3D bodies during a simulation step"));
	for (const b3BodyId BodyId : BodyIds)
	{
		if (b3Body_IsValid(BodyId))
		{
			b3DestroyBody(BodyId);
		}
	}
	BodyIds.Reset();
	InstanceScales.Reset();
	UserDatas.Empty();
	DirtyIndices.Reset();
	DirtyTransforms.Reset();
	Subsystem = nullptr;
}
