// Copyright 2026 kerinzeebart. All Rights Reserved.

// Simulate-In-Editor authoring parity tests: auto-derived shapes from a static
// mesh, drive-actor-root semantics (body component as a child of a mesh root),
// and gizmo-style external-move write-back into the Box3D body.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DMath.h"
#include "Box3DSphereShapeComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "PhysicsEngine/BodySetup.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

static constexpr EAutomationTestFlags Box3DParityTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	UWorld* CreateParityTestWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	void DestroyParityTestWorld(UWorld* World)
	{
		World->EndPlay(EEndPlayReason::EndPlayInEditor);
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}

	/** Static ground slab with its top surface at Z=0 (matches the component tests). */
	void SpawnGroundSlab(UWorld* World)
	{
		AActor* GroundActor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* GroundBody = NewObject<UBox3DBodyComponent>(GroundActor);
		GroundActor->SetRootComponent(GroundBody);
		GroundBody->BodyType = EBox3DBodyType::Static;
		GroundBody->SetWorldLocation(FVector(0, 0, -50.0));
		GroundBody->RegisterComponent();
		UBox3DBoxShapeComponent* Slab = NewObject<UBox3DBoxShapeComponent>(GroundActor);
		Slab->HalfExtent = FVector(5000.0, 5000.0, 50.0);
		Slab->AttachToComponent(GroundBody, FAttachmentTransformRules::KeepRelativeTransform);
		Slab->RegisterComponent();
	}

	UStaticMesh* CreateSimpleCollisionTestMesh()
	{
		UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
		Mesh->CreateBodySetup();
		UBodySetup* BodySetup = Mesh->GetBodySetup();
		check(BodySetup);

		FKSphereElem Sphere;
		Sphere.Center = FVector(120.0, 0.0, 0.0);
		Sphere.Radius = 30.0f;
		BodySetup->AggGeom.SphereElems.Add(Sphere);

		FKBoxElem Box;
		Box.Center = FVector(0.0, 160.0, 0.0);
		Box.Rotation = FRotator(0.0, 35.0, 0.0);
		Box.X = 80.0f;
		Box.Y = 120.0f;
		Box.Z = 100.0f;
		BodySetup->AggGeom.BoxElems.Add(Box);

		FKSphylElem Capsule;
		Capsule.Center = FVector(0.0, 0.0, 180.0);
		Capsule.Rotation = FRotator(20.0, 0.0, 0.0);
		Capsule.Radius = 20.0f;
		Capsule.Length = 100.0f;
		BodySetup->AggGeom.SphylElems.Add(Capsule);

		FKConvexElem Convex;
		for (const FVector& Point : { FVector(-30.0, -30.0, -30.0), FVector(30.0, -30.0, -30.0),
			FVector(-30.0, 30.0, -30.0), FVector(30.0, 30.0, -30.0),
			FVector(-30.0, -30.0, 30.0), FVector(30.0, -30.0, 30.0),
			FVector(-30.0, 30.0, 30.0), FVector(30.0, 30.0, 30.0) })
		{
			Convex.VertexData.Add(Point);
		}
		Convex.SetTransform(FTransform(FRotator(25.0, 0.0, 0.0), FVector(-200.0, 0.0, 0.0)));
		BodySetup->AggGeom.ConvexElems.Add(Convex);

		FKBoxElem QueryOnlyBox;
		QueryOnlyBox.Center = FVector(0.0, -500.0, 0.0);
		QueryOnlyBox.X = 100.0f;
		QueryOnlyBox.Y = 100.0f;
		QueryOnlyBox.Z = 100.0f;
		QueryOnlyBox.SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		BodySetup->AggGeom.BoxElems.Add(QueryOnlyBox);

		return Mesh;
	}

	FVector GetShapeAABBCenter(b3ShapeId ShapeId)
	{
		const b3AABB Bounds = b3Shape_GetAABB(ShapeId);
		return Box3DMath::ToUEVector(0.5f * (Bounds.lowerBound + Bounds.upperBound));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DParitySimpleCollisionTest, "Box3D.Parity.AutoShapeFromSimpleCollision", Box3DParityTestFlags)
bool FBox3DParitySimpleCollisionTest::RunTest(const FString& Parameters)
{
	// A component with an authored BodySetup must preserve its simple collision
	// rather than replacing it with a bounds box. This also covers non-uniform
	// component scale and query-only shape rejection.
	UWorld* World = CreateParityTestWorld(TEXT("Box3DParitySimpleCollision"));

	bool bOk = true;
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UStaticMeshComponent* MeshRoot = NewObject<UStaticMeshComponent>(Actor);
		MeshRoot->SetStaticMesh(CreateSimpleCollisionTestMesh());
		MeshRoot->SetMobility(EComponentMobility::Movable);
		MeshRoot->SetWorldScale3D(FVector(1.5, 0.75, 2.0));
		Actor->SetRootComponent(MeshRoot);
		MeshRoot->RegisterComponent();

		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
		Body->BodyType = EBox3DBodyType::Dynamic;
		Body->AttachToComponent(MeshRoot, FAttachmentTransformRules::KeepRelativeTransform);
		Body->RegisterComponent();

		bOk &= TestTrue(TEXT("Body created from simple collision"), Body->HasValidBody());
		bOk &= TestEqual(TEXT("Only four physics-enabled simple shapes are created"), b3Body_GetShapeCount(Body->GetBodyId()), 4);
		bOk &= TestTrue(TEXT("Simple collision contributes mass"), Body->GetBodyMass() > 0.0f);

		b3ShapeId ShapeIds[4] = { b3_nullShapeId, b3_nullShapeId, b3_nullShapeId, b3_nullShapeId };
		const int32 ShapesWritten = b3Body_GetShapes(Body->GetBodyId(), ShapeIds, UE_ARRAY_COUNT(ShapeIds));
		bOk &= TestEqual(TEXT("All simple shape ids are returned"), ShapesWritten, static_cast<int32>(UE_ARRAY_COUNT(ShapeIds)));

		bool bFoundSphere = false;
		bool bFoundCapsule = false;
		bool bFoundBoxHull = false;
		bool bFoundConvexHull = false;
		for (const b3ShapeId ShapeId : ShapeIds)
		{
			bOk &= TestTrue(TEXT("Auto-derived shape id is valid"), b3Shape_IsValid(ShapeId));
			const FVector Center = GetShapeAABBCenter(ShapeId);
			switch (b3Shape_GetType(ShapeId))
			{
				case b3_sphereShape:
					bFoundSphere = true;
					bOk &= TestEqual(TEXT("Sphere center respects component scale"), Center, FVector(180.0, 0.0, 0.0), 0.1);
					break;
				case b3_capsuleShape:
					bFoundCapsule = true;
					bOk &= TestEqual(TEXT("Capsule center respects component scale"), Center, FVector(0.0, 0.0, 360.0), 0.1);
					break;
				case b3_hullShape:
					if (Center.Equals(FVector(0.0, 120.0, 0.0), 0.1))
					{
						bFoundBoxHull = true;
					}
					else if (Center.Equals(FVector(-300.0, 0.0, 0.0), 0.1))
					{
						bFoundConvexHull = true;
					}
					else
					{
						AddError(FString::Printf(TEXT("Unexpected auto-derived hull center: %s"), *Center.ToString()));
					}
					break;
				default:
					AddError(FString::Printf(TEXT("Unexpected auto-derived shape type: %d"), static_cast<int32>(b3Shape_GetType(ShapeId))));
					break;
			}
		}

		bOk &= TestTrue(TEXT("Rotated box simple collision was derived"), bFoundBoxHull);
		bOk &= TestTrue(TEXT("Transformed convex simple collision was derived"), bFoundConvexHull);
		bOk &= TestTrue(TEXT("Sphere simple collision was derived"), bFoundSphere);
		bOk &= TestTrue(TEXT("Capsule simple collision was derived"), bFoundCapsule);
	}

	DestroyParityTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DParityAutoShapeTest, "Box3D.Parity.AutoShapeFromMesh", Box3DParityTestFlags)
bool FBox3DParityAutoShapeTest::RunTest(const FString& Parameters)
{
	// Add-component-to-a-mesh-actor flow: static mesh root, body component as
	// an attached CHILD with no shape children. The body must drive the actor
	// root and auto-derive a box shape from the mesh bounds, so the 100 cm
	// engine cube rests with its center at half height.
	UWorld* World = CreateParityTestWorld(TEXT("Box3DParityAutoShape"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyParityTestWorld(World);
			return false;
		}

		SpawnGroundSlab(World);

		UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!TestNotNull(TEXT("Engine cube mesh loaded"), CubeMesh))
		{
			DestroyParityTestWorld(World);
			return false;
		}

		AActor* CubeActor = World->SpawnActor<AActor>();
		UStaticMeshComponent* MeshRoot = NewObject<UStaticMeshComponent>(CubeActor);
		MeshRoot->SetStaticMesh(CubeMesh);
		CubeActor->SetRootComponent(MeshRoot);
		MeshRoot->SetWorldLocation(FVector(0, 0, 200.0));
		MeshRoot->RegisterComponent();

		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(CubeActor);
		Body->BodyType = EBox3DBodyType::Dynamic;
		Body->AttachToComponent(MeshRoot, FAttachmentTransformRules::KeepRelativeTransform);
		Body->RegisterComponent();

		bOk &= TestTrue(TEXT("Body valid after registration"), Body->HasValidBody());
		bOk &= TestTrue(TEXT("Body drives the mesh root"), Body->GetDrivenComponent() == MeshRoot);

		for (int32 i = 0; i < 240; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		// 100 cm cube resting on the slab: actor root at half height.
		bOk &= TestEqual(TEXT("Cube actor rests at half height"), CubeActor->GetActorLocation().Z, 50.0, 2.0);
	}

	DestroyParityTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DParityBodyActorAutoShapeTest, "Box3D.Parity.AutoShapeFromBodyActorMesh", Box3DParityTestFlags)
bool FBox3DParityBodyActorAutoShapeTest::RunTest(const FString& Parameters)
{
	// ABox3DBodyActor is the convenience actor that a placed or Blueprint block
	// (e.g. BP_ImpulseCube) derives from: a UBox3DBodyComponent ROOT with a
	// visual-only child mesh and NO explicit shape children. The driven
	// component is the non-primitive body, so the auto-shape path must reach the
	// child mesh; otherwise the body has no collision, falls through the world,
	// and the block "does not fall right" (the reported bug).
	UWorld* World = CreateParityTestWorld(TEXT("Box3DParityBodyActorAutoShape"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyParityTestWorld(World);
			return false;
		}

		SpawnGroundSlab(World);

		UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!TestNotNull(TEXT("Engine cube mesh loaded"), CubeMesh))
		{
			DestroyParityTestWorld(World);
			return false;
		}

		// Deferred spawn so the mesh is assigned BEFORE BeginPlay/CreateBody,
		// matching a Blueprint whose mesh is authored at edit time.
		const FTransform SpawnTransform(FVector(0, 0, 200.0));
		ABox3DBodyActor* Actor = World->SpawnActorDeferred<ABox3DBodyActor>(
			ABox3DBodyActor::StaticClass(), SpawnTransform);
		if (!TestNotNull(TEXT("Body actor spawned"), Actor))
		{
			DestroyParityTestWorld(World);
			return false;
		}
		Actor->GetMeshComponent()->SetStaticMesh(CubeMesh);
		Actor->FinishSpawning(SpawnTransform);

		UBox3DBodyComponent* Body = Actor->GetBodyComponent();
		bOk &= TestTrue(TEXT("Body valid after spawn"), Body->HasValidBody());
		bOk &= TestTrue(TEXT("Auto-shape derived a collision shape from the child mesh"),
			b3Body_GetShapeCount(Body->GetBodyId()) > 0);

		for (int32 i = 0; i < 240; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		// 100 cm engine cube resting on the slab: actor root at half height.
		bOk &= TestEqual(TEXT("Body-actor cube rests at half height instead of falling through"),
			Actor->GetActorLocation().Z, 50.0, 2.0);
	}

	DestroyParityTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DParityBodyActorDefaultMeshTest, "Box3D.Parity.BodyActorHasDefaultVisibleMesh", Box3DParityTestFlags)
bool FBox3DParityBodyActorDefaultMeshTest::RunTest(const FString& Parameters)
{
	// Dropping an ABox3DBodyActor (or a BP subclass) with NOTHING configured must
	// yield a VISIBLE, colliding block: the actor ships with a default mesh, so it
	// renders in the editor and the child-mesh auto-shape derives collision from
	// it. This is the "can't see the block / block does nothing" fix — no manual
	// mesh assignment required.
	UWorld* World = CreateParityTestWorld(TEXT("Box3DParityBodyActorDefaultMesh"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyParityTestWorld(World);
			return false;
		}

		SpawnGroundSlab(World);

		// Plain spawn, no configuration: the constructor's default mesh is present
		// before BeginPlay, so CreateBody can auto-derive a shape from it.
		ABox3DBodyActor* Actor = World->SpawnActor<ABox3DBodyActor>(
			ABox3DBodyActor::StaticClass(), FTransform(FVector(0, 0, 200.0)));
		if (!TestNotNull(TEXT("Body actor spawned"), Actor))
		{
			DestroyParityTestWorld(World);
			return false;
		}

		bOk &= TestTrue(TEXT("Body actor ships with a default visible mesh"),
			Actor->GetMeshComponent()->GetStaticMesh() != nullptr);

		UBox3DBodyComponent* Body = Actor->GetBodyComponent();
		bOk &= TestTrue(TEXT("Body valid after spawn"), Body->HasValidBody());
		bOk &= TestTrue(TEXT("Auto-shape derived from the default mesh"),
			b3Body_GetShapeCount(Body->GetBodyId()) > 0);

		for (int32 i = 0; i < 240; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		bOk &= TestEqual(TEXT("Default-mesh body rests at half height instead of doing nothing"),
			Actor->GetActorLocation().Z, 50.0, 2.0);
	}

	DestroyParityTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DParityGizmoWritebackTest, "Box3D.Parity.GizmoWriteback", Box3DParityTestFlags)
bool FBox3DParityGizmoWritebackTest::RunTest(const FString& Parameters)
{
	// External moves (editor gizmo during Simulate, SetActorLocation from
	// script) must teleport the Box3D body, zero its momentum, and wake it.
	UWorld* World = CreateParityTestWorld(TEXT("Box3DParityGizmo"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyParityTestWorld(World);
			return false;
		}

		SpawnGroundSlab(World);

		AActor* BallActor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* BallBody = NewObject<UBox3DBodyComponent>(BallActor);
		BallActor->SetRootComponent(BallBody);
		BallBody->BodyType = EBox3DBodyType::Dynamic;
		BallBody->SetWorldLocation(FVector(0, 0, 200.0));
		BallBody->RegisterComponent();
		UBox3DSphereShapeComponent* BallShape = NewObject<UBox3DSphereShapeComponent>(BallActor);
		BallShape->Radius = 25.0f;
		BallShape->AttachToComponent(BallBody, FAttachmentTransformRules::KeepRelativeTransform);
		BallShape->RegisterComponent();

		for (int32 i = 0; i < 180; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		bOk &= TestEqual(TEXT("Ball settled on slab"), BallActor->GetActorLocation().Z, 25.0, 1.0);

		// Gizmo-style external move: reposition the actor mid-simulation.
		BallActor->SetActorLocation(FVector(500, 0, 300.0));
		Subsystem->Tick(1.0f / 60.0f);

		const FVector BodyPos = Box3DMath::ToUEPos(b3Body_GetPosition(BallBody->GetBodyId()));
		bOk &= TestEqual(TEXT("Body teleported to the authored X"), BodyPos.X, 500.0, 1.0);

		// Simulation resumes from the new pose: the ball falls straight down.
		for (int32 i = 0; i < 240; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		bOk &= TestEqual(TEXT("Ball rests on slab at new spot"), BallActor->GetActorLocation().Z, 25.0, 2.0);
		bOk &= TestEqual(TEXT("Ball fell straight down (X kept)"), BallActor->GetActorLocation().X, 500.0, 2.0);
	}

	DestroyParityTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DParityLateExternalTransformTest,
	"Box3D.Parity.LateExternalTransformDefersToNextStep", Box3DParityTestFlags)
bool FBox3DParityLateExternalTransformTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateParityTestWorld(TEXT("Box3DParityLateExternalTransform"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	AActor* Actor = World->SpawnActor<AActor>();
	UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
	Actor->SetRootComponent(Body);
	Body->BodyType = EBox3DBodyType::Dynamic;
	Body->SetWorldLocation(FVector(0.0, 0.0, 500.0));
	Body->RegisterComponent();
	UBox3DSphereShapeComponent* Shape = NewObject<UBox3DSphereShapeComponent>(Actor);
	Shape->Radius = 25.0f;
	Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
	Shape->RegisterComponent();
	const FVector SeedLinearVelocity(120.0, -80.0, 35.0);
	const FVector SeedAngularVelocity(0.4, -0.6, 0.9);
	b3Body_SetLinearVelocity(Body->GetBodyId(), Box3DMath::ToB3Velocity(SeedLinearVelocity));
	b3Body_SetAngularVelocity(Body->GetBodyId(), Box3DMath::ToB3AngularVelocity(SeedAngularVelocity));

	const FVector RequestedLocation(700.0, -350.0, 450.0);
	bool bNativeBodyStayedAtPreCommandPose = false;
	bool bDeferredTeleportObservedAtSafeBoundary = false;
	const FDelegateHandle Handle = Subsystem->OnPreStep.AddLambda(
		[Body, Actor, RequestedLocation, &bNativeBodyStayedAtPreCommandPose,
			&bDeferredTeleportObservedAtSafeBoundary](UBox3DWorldSubsystem& InSubsystem, int64 StepIndex)
		{
			if (StepIndex == 0)
			{
				Actor->SetActorLocation(RequestedLocation, false, nullptr, ETeleportType::TeleportPhysics);
				bNativeBodyStayedAtPreCommandPose = !Box3DMath::ToUEPos(b3Body_GetPosition(Body->GetBodyId()))
					.Equals(RequestedLocation, 0.01);
			}
			else if (StepIndex == 1)
			{
				bDeferredTeleportObservedAtSafeBoundary =
					Box3DMath::ToUEPos(b3Body_GetPosition(Body->GetBodyId())).Equals(RequestedLocation, 0.01) &&
					b3LengthSquared(b3Body_GetLinearVelocity(Body->GetBodyId())) == 0.0f &&
					b3LengthSquared(b3Body_GetAngularVelocity(Body->GetBodyId())) == 0.0f &&
					b3Body_IsAwake(Body->GetBodyId());
			}
		});

	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	bool bOk = TestTrue(TEXT("External transform after endpoint drain is queued, not applied in the active step"),
		bNativeBodyStayedAtPreCommandPose);
	bOk &= TestFalse(TEXT("Late external transform is not silently consumed by the active step"),
		Box3DMath::ToUEPos(b3Body_GetPosition(Body->GetBodyId())).Equals(RequestedLocation, 1.0));

	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	Subsystem->OnPreStep.Remove(Handle);
	bOk &= TestTrue(TEXT("Deferred transform zeroes momentum and wakes at the next safe boundary"),
		bDeferredTeleportObservedAtSafeBoundary);
	const FVector AppliedLocation = Box3DMath::ToUEPos(b3Body_GetPosition(Body->GetBodyId()));
	bOk &= TestEqual(TEXT("Late external transform applies at the following safe boundary"), AppliedLocation.X,
		RequestedLocation.X, 1.0);
	bOk &= TestEqual(TEXT("Late external transform preserves requested Y"), AppliedLocation.Y,
		RequestedLocation.Y, 1.0);

	DestroyParityTestWorld(World);
	return bOk;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DStaticMobilityTest, "Box3D.Parity.StaticMobilityMeshBecomesMovable", Box3DParityTestFlags)
bool FBox3DStaticMobilityTest::RunTest(const FString& Parameters)
{
	// A cube placed from the Place Actors panel is a StaticMeshActor with
	// STATIC mobility. Native Simulate Physics promotes mobility to Movable;
	// a dynamic Box3D body must do the same or UE refuses every move with
	// "Mobility ... has to be 'Movable'" and the mesh never falls.
	UWorld* World = CreateParityTestWorld(TEXT("Box3DMobilityTest"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		SpawnGroundSlab(World);

		AActor* CubeActor = World->SpawnActor<AActor>();
		UStaticMeshComponent* MeshRoot = NewObject<UStaticMeshComponent>(CubeActor);
		MeshRoot->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		MeshRoot->SetMobility(EComponentMobility::Static);
		CubeActor->SetRootComponent(MeshRoot);
		MeshRoot->SetWorldLocation(FVector(0, 0, 200.0));
		MeshRoot->RegisterComponent();

		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(CubeActor);
		Body->BodyType = EBox3DBodyType::Dynamic;
		Body->AttachToComponent(MeshRoot, FAttachmentTransformRules::KeepRelativeTransform);
		Body->RegisterComponent();

		bOk &= TestEqual(TEXT("Mobility promoted to Movable"), MeshRoot->Mobility.GetValue(), EComponentMobility::Movable);

		for (int32 i = 0; i < 240; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		bOk &= TestEqual(TEXT("Cube fell and rests at half height"), CubeActor->GetActorLocation().Z, 50.0, 2.0);
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DParityAutoShapeNonCubeTest, "Box3D.Parity.AutoShapeFromNonCubeMesh", Box3DParityTestFlags)
bool FBox3DParityAutoShapeNonCubeTest::RunTest(const FString& Parameters)
{
	// Auto-shape derivation must key off the mesh's local BOUNDS (a box hull),
	// not off cube-shaped assumptions. Two cases share one slab:
	//   (a) a Sphere mesh -> box hull sized to the sphere's bounds, rests with
	//       its centre at the bounds' half-height.
	//   (b) a Cube mesh under NON-UNIFORM scale -> box hull scaled per-axis,
	//       rests at the scaled half-height.
	// Expected heights are computed from the SAME GetBoundingBox() the
	// production path reads, so the test tracks the derivation rather than
	// hard-coding engine asset dimensions.
	UWorld* World = CreateParityTestWorld(TEXT("Box3DParityAutoShapeNonCube"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyParityTestWorld(World);
			return false;
		}

		SpawnGroundSlab(World);

		UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!TestNotNull(TEXT("Engine sphere mesh loaded"), SphereMesh) ||
			!TestNotNull(TEXT("Engine cube mesh loaded"), CubeMesh))
		{
			DestroyParityTestWorld(World);
			return false;
		}

		// (a) Sphere mesh, uniform scale, at X=0. Rest Z = bounds half-extent Z.
		const double SphereExtentZ = SphereMesh->GetBoundingBox().GetExtent().Z;
		AActor* SphereActor = World->SpawnActor<AActor>();
		UStaticMeshComponent* SphereRoot = NewObject<UStaticMeshComponent>(SphereActor);
		SphereRoot->SetStaticMesh(SphereMesh);
		SphereActor->SetRootComponent(SphereRoot);
		SphereRoot->SetWorldLocation(FVector(0, 0, 300.0));
		SphereRoot->RegisterComponent();
		UBox3DBodyComponent* SphereBody = NewObject<UBox3DBodyComponent>(SphereActor);
		SphereBody->BodyType = EBox3DBodyType::Dynamic;
		SphereBody->AttachToComponent(SphereRoot, FAttachmentTransformRules::KeepRelativeTransform);
		SphereBody->RegisterComponent();
		bOk &= TestTrue(TEXT("Sphere body valid (auto-shape)"), SphereBody->HasValidBody());

		// (b) Cube mesh under non-uniform scale, well to the side at X=2000.
		const FVector CubeScale(0.5, 1.5, 2.0); // non-uniform on every axis
		const double CubeExtentZ = CubeMesh->GetBoundingBox().GetExtent().Z * CubeScale.Z;
		AActor* CubeActor = World->SpawnActor<AActor>();
		UStaticMeshComponent* CubeRoot = NewObject<UStaticMeshComponent>(CubeActor);
		CubeRoot->SetStaticMesh(CubeMesh);
		CubeActor->SetRootComponent(CubeRoot);
		CubeRoot->SetWorldScale3D(CubeScale);
		CubeRoot->SetWorldLocation(FVector(2000.0, 0, 400.0));
		CubeRoot->RegisterComponent();
		UBox3DBodyComponent* CubeBody = NewObject<UBox3DBodyComponent>(CubeActor);
		CubeBody->BodyType = EBox3DBodyType::Dynamic;
		CubeBody->AttachToComponent(CubeRoot, FAttachmentTransformRules::KeepRelativeTransform);
		CubeBody->RegisterComponent();
		bOk &= TestTrue(TEXT("Cube body valid (auto-shape)"), CubeBody->HasValidBody());

		for (int32 i = 0; i < 300; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		bOk &= TestEqual(
			FString::Printf(TEXT("Sphere-mesh box rests at bounds half-height (%.1f cm)"), SphereExtentZ),
			SphereActor->GetActorLocation().Z, SphereExtentZ, 3.0);
		bOk &= TestEqual(
			FString::Printf(TEXT("Non-uniform cube rests at scaled half-height (%.1f cm)"), CubeExtentZ),
			CubeActor->GetActorLocation().Z, CubeExtentZ, 3.0);
	}

	DestroyParityTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DParityExclusiveSolverTest, "Box3D.Parity.DisablesChaosSimulation", Box3DParityTestFlags)
bool FBox3DParityExclusiveSolverTest::RunTest(const FString& Parameters)
{
	// Add-component-and-go must not leave the mesh root owned by both Box3D
	// and Chaos. Collision stays configured on the primitive; only Chaos
	// simulation is disabled.
	UWorld* World = CreateParityTestWorld(TEXT("Box3DExclusiveSolver"));

	bool bOk = true;
	{
		UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!TestNotNull(TEXT("Engine cube mesh loaded"), CubeMesh))
		{
			DestroyParityTestWorld(World);
			return false;
		}

		AActor* CubeActor = World->SpawnActor<AActor>();
		UStaticMeshComponent* MeshRoot = NewObject<UStaticMeshComponent>(CubeActor);
		MeshRoot->SetStaticMesh(CubeMesh);
		MeshRoot->SetMobility(EComponentMobility::Movable);
		CubeActor->SetRootComponent(MeshRoot);
		MeshRoot->RegisterComponent();
		MeshRoot->SetSimulatePhysics(true);
		bOk &= TestTrue(TEXT("Chaos simulation starts enabled for the test"), MeshRoot->IsSimulatingPhysics());

		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(CubeActor);
		Body->BodyType = EBox3DBodyType::Dynamic;
		Body->AttachToComponent(MeshRoot, FAttachmentTransformRules::KeepRelativeTransform);
		Body->RegisterComponent();

		bOk &= TestTrue(TEXT("Box3D body is valid"), Body->HasValidBody());
		bOk &= TestFalse(TEXT("Box3D disables Chaos simulation on the driven primitive"),
			MeshRoot->IsSimulatingPhysics());
	}

	DestroyParityTestWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
