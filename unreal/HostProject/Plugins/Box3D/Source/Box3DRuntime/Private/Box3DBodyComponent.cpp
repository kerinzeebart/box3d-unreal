// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DBodyComponent.h"
#include "Box3DMath.h"
#include "Box3DRuntimeLog.h"
#include "Box3DShapeComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "PhysicsEngine/BodySetup.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

namespace
{
	b3BodyType ToB3BodyType(EBox3DBodyType Type)
	{
		switch (Type)
		{
			case EBox3DBodyType::Static: return b3_staticBody;
			case EBox3DBodyType::Kinematic: return b3_kinematicBody;
			default: return b3_dynamicBody;
		}
	}

	void EnsureExclusiveSolverOwnership(USceneComponent* Driven, const UBox3DBodyComponent* Body)
	{
		UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Driven);
		if (!Primitive || !Primitive->IsSimulatingPhysics())
		{
			return;
		}

		UE_LOG(LogBox3D, Warning,
			TEXT("%s: disabling Chaos simulation on %s because Box3D owns this body's motion"),
			*Body->GetPathName(), *Primitive->GetPathName());
		Primitive->SetSimulatePhysics(false);
		ensureMsgf(!Primitive->IsSimulatingPhysics(),
			TEXT("Box3D could not disable Chaos simulation on its driven component"));
	}

	bool IsPhysicsEnabled(const FKShapeElem& Element)
	{
		return CollisionEnabledHasPhysics(Element.GetCollisionEnabled());
	}

	b3ShapeDef MakeAutoShapeDef(bool bEnableHitEvents, const FKShapeElem& Element)
	{
		b3ShapeDef Def = b3DefaultShapeDef();
		Def.enableHitEvents = bEnableHitEvents;
		if (!Element.GetContributeToMass())
		{
			// Box3D has no separate "contributes to mass" bit. Zero density
			// preserves collision while excluding this simple-collision element
			// from the body's automatic mass calculation.
			Def.density = 0.0f;
		}
		return Def;
	}

	int32 CreateSimpleCollisionShapes(b3BodyId BodyId, const UBodySetup& BodySetup, const FVector& ComponentScale,
		bool bEnableHitEvents)
	{
		const FKAggregateGeom& Aggregate = BodySetup.AggGeom;
		int32 ShapeCount = 0;

		for (const FKSphereElem& Element : Aggregate.SphereElems)
		{
			if (!IsPhysicsEnabled(Element))
			{
				continue;
			}

			const FKSphereElem Scaled = Element.GetFinalScaled(ComponentScale, FTransform::Identity);
			if (Scaled.Radius <= KINDA_SMALL_NUMBER)
			{
				continue;
			}

			const b3Sphere Sphere = { Box3DMath::ToB3Vector(Scaled.Center), Box3DMath::ToB3Length(Scaled.Radius) };
			const b3ShapeDef Def = MakeAutoShapeDef(bEnableHitEvents, Element);
			ShapeCount += b3Shape_IsValid(b3CreateSphereShape(BodyId, &Def, &Sphere)) ? 1 : 0;
		}

		for (const FKBoxElem& Element : Aggregate.BoxElems)
		{
			if (!IsPhysicsEnabled(Element))
			{
				continue;
			}

			const FKBoxElem Scaled = Element.GetFinalScaled(ComponentScale, FTransform::Identity);
			if (Scaled.X <= KINDA_SMALL_NUMBER || Scaled.Y <= KINDA_SMALL_NUMBER || Scaled.Z <= KINDA_SMALL_NUMBER)
			{
				continue;
			}

			const b3Vec3 HalfExtent = Box3DMath::ToB3Extent(0.5f * FVector(Scaled.X, Scaled.Y, Scaled.Z));
			const b3BoxHull Hull = b3MakeBoxHull(HalfExtent.x, HalfExtent.y, HalfExtent.z);
			const b3Transform Transform = { Box3DMath::ToB3Vector(Scaled.Center),
				Box3DMath::ToB3Quat(Scaled.Rotation.Quaternion()) };
			const b3ShapeDef Def = MakeAutoShapeDef(bEnableHitEvents, Element);
			ShapeCount += b3Shape_IsValid(b3CreateTransformedHullShape(BodyId, &Def, &Hull.base, Transform, b3Vec3_one)) ? 1 : 0;
		}

		for (const FKSphylElem& Element : Aggregate.SphylElems)
		{
			if (!IsPhysicsEnabled(Element))
			{
				continue;
			}

			const FKSphylElem Scaled = Element.GetFinalScaled(ComponentScale, FTransform::Identity);
			if (Scaled.Radius <= KINDA_SMALL_NUMBER || Scaled.Length <= KINDA_SMALL_NUMBER)
			{
				continue;
			}

			const FTransform Transform(Scaled.Rotation, Scaled.Center);
			const FVector HalfAxis(0.0f, 0.0f, 0.5f * Scaled.Length);
			const b3Capsule Capsule = { Box3DMath::ToB3Vector(Transform.TransformPosition(-HalfAxis)),
				Box3DMath::ToB3Vector(Transform.TransformPosition(HalfAxis)),
				Box3DMath::ToB3Length(Scaled.Radius) };
			const b3ShapeDef Def = MakeAutoShapeDef(bEnableHitEvents, Element);
			ShapeCount += b3Shape_IsValid(b3CreateCapsuleShape(BodyId, &Def, &Capsule)) ? 1 : 0;
		}

		// Box3D hulls use uint8 indices internally, so the requested final hull
		// vertex count must stay below 255. b3CreateHull still accepts the full
		// authored point set and deterministically reduces it when necessary.
		constexpr int32 MaxBox3DHullVertices = 254;
		for (const FKConvexElem& Element : Aggregate.ConvexElems)
		{
			if (!IsPhysicsEnabled(Element) || Element.VertexData.Num() < 4 || !Element.GetTransform().IsValid())
			{
				continue;
			}

			TArray<b3Vec3, TInlineAllocator<64>> Points;
			Points.Reserve(Element.VertexData.Num());
			const FTransform ElementTransform = Element.GetTransform();
			for (const FVector& Vertex : Element.VertexData)
			{
				// Match UE's simple-collision cooking path: transform vertices from
				// the convex-element frame into body space, then apply component scale.
				Points.Add(Box3DMath::ToB3Vector(ElementTransform.TransformPosition(Vertex) * ComponentScale));
			}

			b3HullData* Hull = b3CreateHull(Points.GetData(), Points.Num(), FMath::Min(Points.Num(), MaxBox3DHullVertices));
			if (!Hull)
			{
				continue;
			}

			const b3ShapeDef Def = MakeAutoShapeDef(bEnableHitEvents, Element);
			ShapeCount += b3Shape_IsValid(b3CreateHullShape(BodyId, &Def, Hull)) ? 1 : 0;
			b3DestroyHull(Hull);
		}

		return ShapeCount;
	}

	int32 GetUnsupportedSimpleCollisionElementCount(const FKAggregateGeom& Aggregate)
	{
		return Aggregate.TaperedCapsuleElems.Num() + Aggregate.LevelSetElems.Num() + Aggregate.SkinnedLevelSetElems.Num() +
			Aggregate.MLLevelSetElems.Num() + Aggregate.SkinnedTriangleMeshElems.Num();
	}

	// First static-mesh descendant (with a mesh assigned) attached under Root,
	// breadth-first for a deterministic, predictable pick. Used when the driven
	// component is itself a non-primitive body (the ABox3DBodyActor pattern:
	// body-component root + visual-only child mesh) so auto-shape can still reach
	// the mesh the actor actually shows.
	UStaticMeshComponent* FindAutoShapeChildMesh(const USceneComponent* Root)
	{
		TArray<USceneComponent*> Queue;
		for (USceneComponent* Child : Root->GetAttachChildren())
		{
			Queue.Add(Child);
		}
		for (int32 Index = 0; Index < Queue.Num(); ++Index)
		{
			USceneComponent* Child = Queue[Index];
			if (!Child)
			{
				continue;
			}
			if (UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Child))
			{
				if (Mesh->GetStaticMesh())
				{
					return Mesh;
				}
			}
			for (USceneComponent* Grandchild : Child->GetAttachChildren())
			{
				Queue.Add(Grandchild);
			}
		}
		return nullptr;
	}
}

bool UBox3DBodyComponent::HasValidBody() const
{
	return b3Body_IsValid(BodyId);
}

USceneComponent* UBox3DBodyComponent::GetDrivenComponent() const
{
	if (const AActor* Owner = GetOwner())
	{
		USceneComponent* Root = Owner->GetRootComponent();
		if (Root && Root != this)
		{
			return Root;
		}
	}
	return const_cast<UBox3DBodyComponent*>(this);
}

FTransform UBox3DBodyComponent::GetBodyFrameTransform() const
{
	return GetDrivenComponent()->GetComponentTransform();
}

FTransform UBox3DBodyComponent::GetCurrentFixedStepTransform() const
{
	return HasValidBody() ? CurrStepTransform : GetBodyFrameTransform();
}

void UBox3DBodyComponent::BeginPlay()
{
	Super::BeginPlay();
	CreateBody();
}

void UBox3DBodyComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DestroyBody();
	Super::EndPlay(EndPlayReason);
}

void UBox3DBodyComponent::CreateBody()
{
	Subsystem = GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		UE_LOG(LogBox3D, Warning, TEXT("%s: no Box3D subsystem in world %s; body not created"),
			*GetPathName(), GetWorld() ? *GetWorld()->GetName() : TEXT("<null>"));
		return;
	}

	checkf(!Subsystem->IsStepping(), TEXT("Cannot create Box3D bodies during a simulation step"));

	UserData.Sink = this;
	UserData.InstanceIndex = INDEX_NONE;

	USceneComponent* Driven = GetDrivenComponent();
	// A primitive can retain its collision/overlap configuration for gameplay,
	// but only one solver may own its transform. This mirrors native Simulate
	// Physics authoring while keeping Box3D a bolt-on solver rather than a
	// replacement for Chaos.
	EnsureExclusiveSolverOwnership(Driven, this);

	// Same behavior as ticking native Simulate Physics: a simulated body must
	// be Movable or UE refuses every transform update ("Mobility ... has to be
	// 'Movable'"). Cubes placed from the Place Actors panel default to Static.
	if (BodyType != EBox3DBodyType::Static && Driven->Mobility != EComponentMobility::Movable)
	{
		UE_LOG(LogBox3D, Log, TEXT("%s: promoting %s to Movable mobility so Box3D can move it"),
			*GetPathName(), *Driven->GetName());
		Driven->SetMobility(EComponentMobility::Movable);
	}

	const FTransform WorldTransform = Driven->GetComponentTransform();

	b3BodyDef Def = b3DefaultBodyDef();
	Def.type = ToB3BodyType(BodyType);
	Def.position = Box3DMath::ToB3Pos(WorldTransform.GetLocation());
	Def.rotation = Box3DMath::ToB3Quat(WorldTransform.GetRotation());
	Def.linearDamping = LinearDamping;
	Def.angularDamping = AngularDamping;
	Def.gravityScale = GravityScale;
	Def.enableSleep = bEnableSleep;
	Def.isBullet = bIsBullet;
	Def.linearVelocity = Box3DMath::ToB3Vector(InitialLinearVelocity);
	Def.angularVelocity = Box3DMath::ToB3AngularVelocity(InitialAngularVelocity);
	Def.userData = &UserData;

	BodyId = b3CreateBody(Subsystem->GetBox3DWorldId(), &Def);

	PrevStepTransform = WorldTransform;
	CurrStepTransform = WorldTransform;

	// Shapes registered before the body existed (or discovered below if the
	// body registered first and shapes attached later add themselves).
	for (UBox3DShapeComponent* Shape : Shapes)
	{
		if (Shape)
		{
			// b3DestroyBody removes all attached native shapes. Clear any stale
			// handles left by a previous world before creating replacements.
			Shape->ForgetBox3DShapes();
			Shape->CreateBox3DShapes(this, BodyId);
		}
	}

	// No explicit shapes: derive from the driven component's authored simple
	// collision, falling back to a static mesh's bounds only when it has no
	// simple collision at all.
	bool bHasAutoShape = false;
	if (Shapes.Num() == 0)
	{
		bHasAutoShape = TryCreateAutoShape(Driven);
	}

	if (BodyType == EBox3DBodyType::Dynamic && Shapes.Num() == 0 && !bHasAutoShape)
	{
		UE_LOG(LogBox3D, Warning,
			TEXT("%s: dynamic body has no collision shape and no mesh to derive one from; it will not collide. Assign a Static Mesh to the driven/child mesh component, or add a UBox3DShapeComponent child."),
			*GetPathName());
	}

	if (BodyType != EBox3DBodyType::Static)
	{
		SyncRenderHandle = Subsystem->OnSyncRender.AddUObject(this, &UBox3DBodyComponent::HandleSyncRender);
	}

	// External moves of the driven component (editor gizmo during Simulate,
	// SetActorLocation from script) are pushed back into Box3D.
	ObservedComponent = Driven;
	TransformUpdatedHandle = Driven->TransformUpdated.AddUObject(this, &UBox3DBodyComponent::HandleDrivenTransformUpdated);
}

void UBox3DBodyComponent::DestroyBody()
{
	USceneComponent* Observed = ObservedComponent.Get();
	if (Observed && TransformUpdatedHandle.IsValid())
	{
		Observed->TransformUpdated.Remove(TransformUpdatedHandle);
	}
	TransformUpdatedHandle.Reset();
	ObservedComponent.Reset();
	if (Subsystem && SyncRenderHandle.IsValid())
	{
		Subsystem->OnSyncRender.Remove(SyncRenderHandle);
		SyncRenderHandle.Reset();
	}
	if (b3Body_IsValid(BodyId))
	{
		checkf(!Subsystem || !Subsystem->IsStepping(), TEXT("Cannot destroy Box3D bodies during a simulation step"));
		b3DestroyBody(BodyId);
	}
	for (UBox3DShapeComponent* Shape : Shapes)
	{
		if (Shape)
		{
			// The body owns and destroys its native shapes as a unit.
			Shape->ForgetBox3DShapes();
		}
	}
	BodyId = b3_nullBodyId;
	Subsystem = nullptr;
}

void UBox3DBodyComponent::AddShape(UBox3DShapeComponent* Shape)
{
	if (!Shape || Shapes.Contains(Shape))
	{
		return;
	}

	Shape->SetOwningBody(this);
	Shapes.Add(Shape);
	if (HasValidBody())
	{
		checkf(!Subsystem->IsStepping(), TEXT("Cannot add Box3D shapes during a simulation step"));
		Shape->ForgetBox3DShapes();
		Shape->CreateBox3DShapes(this, BodyId);
	}
}

void UBox3DBodyComponent::RemoveShape(UBox3DShapeComponent* Shape)
{
	if (!Shape || Shapes.RemoveSingle(Shape) == 0)
	{
		return;
	}

	if (HasValidBody())
	{
		checkf(!Subsystem->IsStepping(), TEXT("Cannot remove Box3D shapes during a simulation step"));
		Shape->DestroyBox3DShapes();
	}
	else
	{
		Shape->ForgetBox3DShapes();
	}
	Shape->SetOwningBody(nullptr);
}

void UBox3DBodyComponent::OnBox3DBodyMoved(int32 /*InstanceIndex*/, const b3WorldTransform& NewTransform, bool bFellAsleep)
{
	PrevStepTransform = bHasEverMoved ? CurrStepTransform : Box3DMath::ToUETransform(NewTransform);
	CurrStepTransform = Box3DMath::ToUETransform(NewTransform);
	CurrStepTransform.SetScale3D(GetBodyFrameTransform().GetScale3D());
	PrevStepTransform.SetScale3D(CurrStepTransform.GetScale3D());
	bHasEverMoved = true;
	bHasPendingMotion = true;

	if (bFellAsleep)
	{
		// Snap to the final pose; no interpolation while asleep.
		ApplySimTransform(CurrStepTransform);
		bHasPendingMotion = false;
	}
}

void UBox3DBodyComponent::HandleSyncRender(float Alpha)
{
	if (!bHasPendingMotion)
	{
		return;
	}

	FTransform Blended;
	Blended.Blend(PrevStepTransform, CurrStepTransform, Alpha);
	ApplySimTransform(Blended);
}

void UBox3DBodyComponent::ApplySimTransform(const FTransform& NewTransform)
{
	// Guarded so HandleDrivenTransformUpdated ignores our own writes.
	bApplyingSimTransform = true;
	GetDrivenComponent()->SetWorldTransform(NewTransform, false, nullptr, ETeleportType::TeleportPhysics);
	bApplyingSimTransform = false;
}

void UBox3DBodyComponent::HandleDrivenTransformUpdated(
	USceneComponent* UpdatedComponent, EUpdateTransformFlags /*UpdateTransformFlags*/, ETeleportType /*Teleport*/)
{
	if (bApplyingSimTransform || !UpdatedComponent || !Subsystem)
	{
		return;
	}

	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	if (!Endpoint)
	{
		return;
	}

	const FTransform NewWorld = UpdatedComponent->GetComponentTransform();
	const TWeakObjectPtr<UBox3DBodyComponent> WeakThis(this);
	Endpoint->Submit([WeakThis, NewWorld](UBox3DWorldSubsystem& CommandSubsystem)
		{
			UBox3DBodyComponent* Body = WeakThis.Get();
			if (!Body || Body->Subsystem != &CommandSubsystem || CommandSubsystem.IsStepping() ||
				!b3Body_IsValid(Body->BodyId))
			{
				return;
			}

			// External move (editor gizmo during Simulate, SetActorLocation from
			// script): teleport at the next authoritative boundary, kill momentum,
			// and wake so simulation resumes from the authored pose.
			b3Body_SetTransform(Body->BodyId, Box3DMath::ToB3Pos(NewWorld.GetLocation()),
				Box3DMath::ToB3Quat(NewWorld.GetRotation()));
			b3Body_SetLinearVelocity(Body->BodyId, b3Vec3_zero);
			b3Body_SetAngularVelocity(Body->BodyId, b3Vec3_zero);
			b3Body_SetAwake(Body->BodyId, true);

			// Reset interpolation history so render sync does not blend back toward
			// the pre-teleport pose.
			Body->PrevStepTransform = NewWorld;
			Body->CurrStepTransform = NewWorld;
			Body->bHasPendingMotion = false;
		});
}

bool UBox3DBodyComponent::TryCreateAutoShape(USceneComponent* Driven)
{
	// Preferred: the driven component itself carries the collision (mesh-as-root
	// authoring, Place-Actors cubes, C++ demos).
	if (DeriveAutoShapesFromComponent(Driven))
	{
		return true;
	}

	// Fallback for the ABox3DBodyActor pattern: the UBox3DBodyComponent is the
	// actor root and the mesh is a visual-only CHILD, so the driven component is
	// not a primitive. Derive collision from the first child static mesh instead,
	// otherwise a placed/Blueprint block gets a shapeless body that never
	// simulates. v1: the child is assumed to sit at the body's origin (identity
	// relative transform) — the same offset limitation documented for explicit
	// shape children; ABox3DBodyActor attaches its mesh at identity.
	if (UStaticMeshComponent* ChildMesh = FindAutoShapeChildMesh(Driven))
	{
		UE_LOG(LogBox3D, Log,
			TEXT("%s: driven component %s has no collision; deriving auto-shape from child mesh %s"),
			*GetPathName(), *Driven->GetName(), *ChildMesh->GetName());
		return DeriveAutoShapesFromComponent(ChildMesh);
	}

	return false;
}

bool UBox3DBodyComponent::DeriveAutoShapesFromComponent(USceneComponent* Source)
{
	UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Source);
	const UBodySetup* BodySetup = Primitive ? Primitive->GetBodySetup() : nullptr;
	if (BodySetup && BodySetup->AggGeom.GetElementCount() > 0)
	{
		const int32 ShapeCount = CreateSimpleCollisionShapes(
			BodyId, *BodySetup, Source->GetComponentTransform().GetScale3D(), bEnableHitEvents);
		const int32 UnsupportedCount = GetUnsupportedSimpleCollisionElementCount(BodySetup->AggGeom);
		if (UnsupportedCount > 0)
		{
			UE_LOG(LogBox3D, Warning, TEXT("%s: skipped %d unsupported simple-collision element(s) on %s; only sphere, box, capsule, and convex are auto-derived"),
				*GetPathName(), UnsupportedCount, *Primitive->GetPathName());
		}
		if (ShapeCount > 0)
		{
			UE_LOG(LogBox3D, Log, TEXT("%s: auto-derived %d Box3D shape(s) from simple collision on %s"),
				*GetPathName(), ShapeCount, *Primitive->GetPathName());
		}
		// An asset with simple collision is authoritative. Do not silently replace
		// unsupported/query-only collision with a mesh-bounds box.
		return ShapeCount > 0;
	}

	const UStaticMeshComponent* MeshComponent = Cast<UStaticMeshComponent>(Source);
	if (!MeshComponent || !MeshComponent->GetStaticMesh())
	{
		return false;
	}

	// Box hull from the mesh's local-space bounds, scaled into world size.
	// A box is mirror-symmetric, so only extents and the center offset convert.
	const FBox Bounds = MeshComponent->GetStaticMesh()->GetBoundingBox();
	const FVector Scale = Source->GetComponentTransform().GetScale3D().GetAbs();
	const FVector HalfExtentUE = Bounds.GetExtent() * Scale;
	const FVector CenterUE = Bounds.GetCenter() * Scale;

	b3ShapeDef Def = b3DefaultShapeDef();
	Def.enableHitEvents = bEnableHitEvents;
	const b3Vec3 Extent = Box3DMath::ToB3Extent(HalfExtentUE);
	const b3BoxHull Hull = b3MakeBoxHull(Extent.x, Extent.y, Extent.z);

	if (CenterUE.IsNearlyZero())
	{
		b3CreateHullShape(BodyId, &Def, &Hull.base);
	}
	else
	{
		const b3Transform Offset = { Box3DMath::ToB3Vector(CenterUE), b3Quat_identity };
		b3CreateTransformedHullShape(BodyId, &Def, &Hull.base, Offset, b3Vec3{ 1.0f, 1.0f, 1.0f });
	}

	UE_LOG(LogBox3D, Log, TEXT("%s: auto-derived box shape (half extents %s cm, center %s cm) from mesh bounds of %s"),
		*GetPathName(), *HalfExtentUE.ToString(), *CenterUE.ToString(), *MeshComponent->GetStaticMesh()->GetName());
	return true;
}

// --- Runtime physics control (Blueprint) ---
// Guard: these mutate/read the Box3D world, so they must not run mid-step.
// The subsystem steps synchronously inside its Tick, so game-thread/Blueprint
// calls are always outside a step; the assert catches a future re-entrant call.

#define BOX3D_ASSERT_NOT_STEPPING() \
	checkf(!Subsystem || !Subsystem->IsStepping(), TEXT("Box3D body API called during a simulation step"))

void UBox3DBodyComponent::AddImpulse(FVector Impulse, bool bWake)
{
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();
	b3Body_ApplyLinearImpulseToCenter(BodyId, Box3DMath::ToB3LinearImpulse(Impulse), bWake);
}

void UBox3DBodyComponent::AddImpulseAtLocation(FVector Impulse, FVector Location, bool bWake)
{
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();
	b3Body_ApplyLinearImpulse(BodyId, Box3DMath::ToB3LinearImpulse(Impulse), Box3DMath::ToB3Pos(Location), bWake);
}

void UBox3DBodyComponent::AddForce(FVector Force, bool bWake)
{
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();
	b3Body_ApplyForceToCenter(BodyId, Box3DMath::ToB3Force(Force), bWake);
}

void UBox3DBodyComponent::AddForceAtLocation(FVector Force, FVector Location, bool bWake)
{
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();
	b3Body_ApplyForce(BodyId, Box3DMath::ToB3Force(Force), Box3DMath::ToB3Pos(Location), bWake);
}

void UBox3DBodyComponent::AddTorque(FVector Torque, bool bWake)
{
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();
	b3Body_ApplyTorque(BodyId, Box3DMath::ToB3Torque(Torque), bWake);
}

void UBox3DBodyComponent::AddAngularImpulse(FVector AngularImpulse, bool bWake)
{
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();
	b3Body_ApplyAngularImpulse(BodyId, Box3DMath::ToB3AngularImpulse(AngularImpulse), bWake);
}

void UBox3DBodyComponent::SetLinearVelocity(FVector Velocity)
{
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();
	b3Body_SetLinearVelocity(BodyId, Box3DMath::ToB3Velocity(Velocity));
}

FVector UBox3DBodyComponent::GetLinearVelocity() const
{
	if (!HasValidBody()) { return FVector::ZeroVector; }
	BOX3D_ASSERT_NOT_STEPPING();
	return Box3DMath::ToUEVelocity(b3Body_GetLinearVelocity(BodyId));
}

void UBox3DBodyComponent::SetAngularVelocity(FVector AngularVelocity)
{
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();
	b3Body_SetAngularVelocity(BodyId, Box3DMath::ToB3AngularVelocity(AngularVelocity));
}

FVector UBox3DBodyComponent::GetAngularVelocity() const
{
	if (!HasValidBody()) { return FVector::ZeroVector; }
	BOX3D_ASSERT_NOT_STEPPING();
	return Box3DMath::ToUEAngularVelocity(b3Body_GetAngularVelocity(BodyId));
}

void UBox3DBodyComponent::WakeBody()
{
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();
	b3Body_SetAwake(BodyId, true);
}

void UBox3DBodyComponent::PutBodyToSleep()
{
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();
	b3Body_SetAwake(BodyId, false);
}

bool UBox3DBodyComponent::IsBodyAwake() const
{
	if (!HasValidBody()) { return false; }
	return b3Body_IsAwake(BodyId);
}

float UBox3DBodyComponent::GetBodyMass() const
{
	if (!HasValidBody()) { return 0.0f; }
	return b3Body_GetMass(BodyId);
}

void UBox3DBodyComponent::SetHitEventsEnabled(bool bEnabled)
{
	bEnableHitEvents = bEnabled;
	if (!HasValidBody()) { return; }
	BOX3D_ASSERT_NOT_STEPPING();

	const int32 ShapeCount = b3Body_GetShapeCount(BodyId);
	if (ShapeCount <= 0)
	{
		return;
	}
	TArray<b3ShapeId> ShapeIds;
	ShapeIds.SetNumUninitialized(ShapeCount);
	const int32 Written = b3Body_GetShapes(BodyId, ShapeIds.GetData(), ShapeCount);
	for (int32 i = 0; i < Written; ++i)
	{
		if (b3Shape_IsValid(ShapeIds[i]))
		{
			b3Shape_EnableHitEvents(ShapeIds[i], bEnabled);
		}
	}
}

#undef BOX3D_ASSERT_NOT_STEPPING

void UBox3DBodyComponent::NotifyBox3DContact(bool bBegin, AActor* OtherActor, USceneComponent* OtherComponent)
{
	if (bBegin)
	{
		OnBox3DContactBegin.Broadcast(OtherActor, OtherComponent);
	}
	else
	{
		OnBox3DContactEnd.Broadcast(OtherActor, OtherComponent);
	}
}

void UBox3DBodyComponent::NotifyBox3DHit(AActor* OtherActor, const FVector& ImpactPoint, const FVector& ImpactNormal, float ApproachSpeedCmS)
{
	OnBox3DHit.Broadcast(OtherActor, ImpactPoint, ImpactNormal, ApproachSpeedCmS);
}
