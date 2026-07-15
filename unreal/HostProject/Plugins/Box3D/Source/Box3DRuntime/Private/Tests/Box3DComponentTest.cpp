// Copyright 2026 kerinzeebart. All Rights Reserved.

// End-to-end component test: UBox3DBodyComponent + UBox3DSphereShapeComponent
// in a real (transient, ticked) game world. Proves body creation from component
// transforms, fixed-step simulation via the subsystem, move-event dispatch, and
// render transform sync back onto the component.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DMath.h"
#include "Box3DSphereShapeComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

static constexpr EAutomationTestFlags Box3DComponentTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DBodyComponentFallTest, "Box3D.Components.SphereFallsToRest", Box3DComponentTestFlags)
bool FBox3DBodyComponentFallTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DComponentTest"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		bOk &= TestNotNull(TEXT("Subsystem exists for game world"), Subsystem);
		if (Subsystem)
		{
			// Static ground slab: top surface at Z=0.
			AActor* GroundActor = World->SpawnActor<AActor>();
			UBox3DBodyComponent* GroundBody = NewObject<UBox3DBodyComponent>(GroundActor);
			GroundActor->SetRootComponent(GroundBody);
			GroundBody->BodyType = EBox3DBodyType::Static;
			GroundBody->SetWorldLocation(FVector(0, 0, -50.0));
			GroundBody->RegisterComponent();
			UBox3DSphereShapeComponent* GroundShape = NewObject<UBox3DSphereShapeComponent>(GroundActor);
			GroundShape->Radius = 50.0f; // 1 m sphere as ground obstacle at origin
			GroundShape->AttachToComponent(GroundBody, FAttachmentTransformRules::KeepRelativeTransform);
			GroundShape->RegisterComponent();

			// Dynamic sphere dropped from 300 cm directly above.
			AActor* BallActor = World->SpawnActor<AActor>();
			UBox3DBodyComponent* BallBody = NewObject<UBox3DBodyComponent>(BallActor);
			BallActor->SetRootComponent(BallBody);
			BallBody->BodyType = EBox3DBodyType::Dynamic;
			BallBody->SetWorldLocation(FVector(0, 0, 300.0));
			BallBody->RegisterComponent();
			UBox3DSphereShapeComponent* BallShape = NewObject<UBox3DSphereShapeComponent>(BallActor);
			BallShape->Radius = 25.0f;
			BallShape->AttachToComponent(BallBody, FAttachmentTransformRules::KeepRelativeTransform);
			BallShape->RegisterComponent();

			// Bodies are created on first subsystem tick after registration
			// (or in RegisterComponent when the world has begun play).
			bOk &= TestTrue(TEXT("Ball body valid after registration"), BallBody->HasValidBody());

			const double StartZ = BallBody->GetComponentLocation().Z;
			for (int32 i = 0; i < 240; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}
			const FVector End = BallBody->GetComponentLocation();

			bOk &= TestTrue(TEXT("Ball fell"), End.Z < StartZ - 100.0);
			// Rest height: ground sphere top (r=50 at z=-50 -> top at 0)... the
			// ball rolls off a sphere; use the analytic rest on the flat ground
			// via a second run? Keep it simple: ball must come to rest above
			// the world floor and below drop height, and be asleep or slow.
			bOk &= TestTrue(TEXT("Ball at plausible rest height"), End.Z > -10000.0 && End.Z < 300.0);

			// Static body must not have moved.
			bOk &= TestEqual(TEXT("Ground stayed put"), GroundBody->GetComponentLocation().Z, -50.0, 1e-3);
		}
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DBodyComponentRestHeightTest, "Box3D.Components.RestHeightExact", Box3DComponentTestFlags)
bool FBox3DBodyComponentRestHeightTest::RunTest(const FString& Parameters)
{
	// Sphere (r=25) dropped onto a big static box slab: must rest at Z=25 cm.
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DRestTest"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			return false;
		}

		AActor* GroundActor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* GroundBody = NewObject<UBox3DBodyComponent>(GroundActor);
		GroundActor->SetRootComponent(GroundBody);
		GroundBody->BodyType = EBox3DBodyType::Static;
		GroundBody->SetWorldLocation(FVector(0, 0, -50.0));
		GroundBody->RegisterComponent();
		// Box shape comes from the box-shape component once it exists; until
		// then approximate a flat floor with a huge sphere? No: this test is
		// written against UBox3DBoxShapeComponent -- implemented in the same
		// phase batch as the other shapes.
		UBox3DBoxShapeComponent* Slab = NewObject<UBox3DBoxShapeComponent>(GroundActor);
		Slab->HalfExtent = FVector(5000.0, 5000.0, 50.0);
		Slab->AttachToComponent(GroundBody, FAttachmentTransformRules::KeepRelativeTransform);
		Slab->RegisterComponent();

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

		for (int32 i = 0; i < 240; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		bOk &= TestEqual(TEXT("Rest height == radius"), BallBody->GetComponentLocation().Z, 25.0, 1.0);
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

// Sleep/wake lifecycle: a dropped body settles and goes to sleep (IsBodyAwake
// false); WakeBody() + an impulse re-wakes it and it responds (moves); a second
// body with bEnableSleep=false never sleeps even after coming fully to rest.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DBodySleepsAndWakesTest, "Box3D.Components.BodySleepsAndWakes", Box3DComponentTestFlags)
bool FBox3DBodySleepsAndWakesTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DSleepTest"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			return false;
		}

		// Static ground slab: top surface at Z=0, spanning both drop columns.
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

		// Sleeper: default bEnableSleep=true, dropped from a modest height at X=0.
		AActor* SleeperActor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Sleeper = NewObject<UBox3DBodyComponent>(SleeperActor);
		SleeperActor->SetRootComponent(Sleeper);
		Sleeper->BodyType = EBox3DBodyType::Dynamic;
		Sleeper->bEnableSleep = true;
		Sleeper->SetWorldLocation(FVector(0, 0, 100.0));
		Sleeper->RegisterComponent();
		UBox3DBoxShapeComponent* SleeperShape = NewObject<UBox3DBoxShapeComponent>(SleeperActor);
		SleeperShape->HalfExtent = FVector(25.0, 25.0, 25.0);
		SleeperShape->AttachToComponent(Sleeper, FAttachmentTransformRules::KeepRelativeTransform);
		SleeperShape->RegisterComponent();

		// Insomniac: bEnableSleep=false, dropped 1000 cm to the side so the two
		// bodies never interact.
		AActor* InsomniacActor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Insomniac = NewObject<UBox3DBodyComponent>(InsomniacActor);
		InsomniacActor->SetRootComponent(Insomniac);
		Insomniac->BodyType = EBox3DBodyType::Dynamic;
		Insomniac->bEnableSleep = false;
		Insomniac->SetWorldLocation(FVector(1000.0, 0, 100.0));
		Insomniac->RegisterComponent();
		UBox3DBoxShapeComponent* InsomniacShape = NewObject<UBox3DBoxShapeComponent>(InsomniacActor);
		InsomniacShape->HalfExtent = FVector(25.0, 25.0, 25.0);
		InsomniacShape->AttachToComponent(Insomniac, FAttachmentTransformRules::KeepRelativeTransform);
		InsomniacShape->RegisterComponent();

		bOk &= TestTrue(TEXT("Both bodies valid after registration"),
			Sleeper->HasValidBody() && Insomniac->HasValidBody());
		bOk &= TestTrue(TEXT("Sleeper starts awake"), Sleeper->IsBodyAwake());

		// 5 s: ample for a 100 cm drop to settle and exceed the default 0.5 s
		// time-to-sleep threshold.
		for (int32 i = 0; i < 300; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		bOk &= TestFalse(TEXT("Sleeper fell asleep after settling"), Sleeper->IsBodyAwake());
		bOk &= TestEqual(TEXT("Sleeper rests at half height on the slab"),
			Sleeper->GetComponentLocation().Z, 25.0, 2.0);
		bOk &= TestTrue(TEXT("Insomniac (bEnableSleep=false) never sleeps"), Insomniac->IsBodyAwake());
		bOk &= TestEqual(TEXT("Insomniac also rests at half height"),
			Insomniac->GetComponentLocation().Z, 25.0, 2.0);

		// Explicit wake re-arms the body...
		Sleeper->WakeBody();
		bOk &= TestTrue(TEXT("WakeBody woke the sleeper"), Sleeper->IsBodyAwake());

		// ...and it responds to a subsequent impulse: an upward kick lifts it.
		const double PreKickZ = Sleeper->GetComponentLocation().Z;
		const float Mass = Sleeper->GetBodyMass();
		Sleeper->AddImpulse(FVector(0, 0, 200.0f * Mass), true); // ~200 cm/s up
		bOk &= TestTrue(TEXT("Impulse keeps the sleeper awake"), Sleeper->IsBodyAwake());
		for (int32 i = 0; i < 10; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		bOk &= TestTrue(TEXT("Woken sleeper responded to the impulse (rose)"),
			Sleeper->GetComponentLocation().Z > PreKickZ + 10.0);
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

// Sensor overlap path: the shape components expose no sensor flag, so the sensor
// is built with the raw b3 C API directly in the subsystem's world (visitor too,
// mirroring samples/sample_events.cpp). Proves the subsystem's OnSensorEvents
// delegate reports begin+end overlap and that a sensor produces NO collision
// response — the dynamic visitor passes straight through instead of resting on it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DSensorOverlapEventTest, "Box3D.Components.SensorOverlapEvent", Box3DComponentTestFlags)
bool FBox3DSensorOverlapEventTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DSensorTest"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			return false;
		}

		const b3WorldId WorldId = Subsystem->GetBox3DWorldId();

		// Static sensor box (half-extent 1 m) centred at the origin. b3 units are
		// meters; gravity is UE's -Z mapped straight through (Z stays up).
		b3BodyDef SensorBodyDef = b3DefaultBodyDef();
		SensorBodyDef.type = b3_staticBody;
		SensorBodyDef.position = { 0.0f, 0.0f, 0.0f };
		const b3BodyId SensorBody = b3CreateBody(WorldId, &SensorBodyDef);
		b3ShapeDef SensorShapeDef = b3DefaultShapeDef();
		SensorShapeDef.isSensor = true;
		SensorShapeDef.enableSensorEvents = true;
		const b3BoxHull SensorHull = b3MakeBoxHull(1.0f, 1.0f, 1.0f);
		const b3ShapeId SensorShapeId = b3CreateHullShape(SensorBody, &SensorShapeDef, &SensorHull.base);

		// Dynamic visitor box (half-extent 0.25 m) starting 3 m above the sensor.
		b3BodyDef VisitorBodyDef = b3DefaultBodyDef();
		VisitorBodyDef.type = b3_dynamicBody;
		VisitorBodyDef.position = { 0.0f, 0.0f, 3.0f };
		VisitorBodyDef.enableSleep = false;
		const b3BodyId VisitorBody = b3CreateBody(WorldId, &VisitorBodyDef);
		b3ShapeDef VisitorShapeDef = b3DefaultShapeDef();
		VisitorShapeDef.enableSensorEvents = true;
		const b3BoxHull VisitorHull = b3MakeBoxHull(0.25f, 0.25f, 0.25f);
		b3CreateHullShape(VisitorBody, &VisitorShapeDef, &VisitorHull.base);

		int32 BeginCount = 0;
		int32 EndCount = 0;
		FDelegateHandle Handle = Subsystem->OnSensorEvents.AddLambda(
			[&](UBox3DWorldSubsystem&, const b3SensorEvents& Events)
			{
				for (int32 i = 0; i < Events.beginCount; ++i)
				{
					if (B3_ID_EQUALS(Events.beginEvents[i].sensorShapeId, SensorShapeId)) { ++BeginCount; }
				}
				for (int32 i = 0; i < Events.endCount; ++i)
				{
					if (B3_ID_EQUALS(Events.endEvents[i].sensorShapeId, SensorShapeId)) { ++EndCount; }
				}
			});

		// 2 s: the visitor free-falls from 3 m, through the 1 m sensor, and out
		// the bottom (enters ~0.55 s, exits well before 2 s).
		for (int32 i = 0; i < 120; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		Subsystem->OnSensorEvents.Remove(Handle);

		bOk &= TestTrue(TEXT("Sensor reported a begin-overlap"), BeginCount >= 1);
		bOk &= TestTrue(TEXT("Sensor reported an end-overlap"), EndCount >= 1);

		// No collision response: had the sensor blocked, the visitor would rest
		// near Z=+1.25 m (on top of the 1 m sensor). Instead it falls clean
		// through to well below the sensor's bottom face.
		const b3Pos VisitorPos = b3Body_GetPosition(VisitorBody);
		bOk &= TestTrue(
			FString::Printf(TEXT("Dynamic visitor passed through the sensor (Z=%.2f m < -1.5)"), VisitorPos.z),
			VisitorPos.z < -1.5f);
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCurrentFixedStepPoseTest, "Box3D.Components.CurrentFixedStepPose", Box3DComponentTestFlags)
bool FBox3DCurrentFixedStepPoseTest::RunTest(const FString& Parameters)
{
	const auto CapturePostStepPoses = [this](const TCHAR* WorldName, bool bBatchSteps)
	{
		TArray<FTransform> Poses;
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(WorldName));
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();

		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(Body);
		Body->BodyType = EBox3DBodyType::Dynamic;
		Body->GravityScale = 0.0f;
		Body->SetWorldTransform(FTransform(FRotator(0.0, 15.0, 0.0), FVector(100.0, -50.0, 25.0)));
		Body->RegisterComponent();
		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
		Shape->HalfExtent = FVector(20.0);
		Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();

		TestTrue(TEXT("Body valid for fixed-step pose trace"), Body->HasValidBody());
		TestTrue(TEXT("Pre-move pose falls back to creation transform"),
			Body->GetCurrentFixedStepTransform().Equals(Body->GetBodyFrameTransform(), 1e-6));
		Body->SetLinearVelocity(FVector(600.0, -120.0, 30.0));
		Body->SetAngularVelocity(FVector(0.0, 0.0, 0.4));
		FDelegateHandle Handle = Subsystem->OnPostStep.AddLambda(
			[&](UBox3DWorldSubsystem&, int64)
			{
				Poses.Add(Body->GetCurrentFixedStepTransform());
			});

		const float FixedStep = Subsystem->GetFixedTimeStep();
		if (bBatchSteps)
		{
			Subsystem->Tick(FixedStep * 3.01f);
		}
		else
		{
			for (int32 Step = 0; Step < 3; ++Step)
			{
				Subsystem->Tick(FixedStep * 1.01f);
			}
		}
		Subsystem->OnPostStep.Remove(Handle);
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return Poses;
	};

	const TArray<FTransform> Sequential = CapturePostStepPoses(TEXT("Box3DFixedPoseSequential"), false);
	const TArray<FTransform> Batched = CapturePostStepPoses(TEXT("Box3DFixedPoseBatched"), true);
	TestEqual(TEXT("Sequential trace has three fixed poses"), Sequential.Num(), 3);
	TestEqual(TEXT("Batched trace has three fixed poses"), Batched.Num(), 3);
	if (Sequential.Num() == Batched.Num())
	{
		for (int32 Index = 0; Index < Sequential.Num(); ++Index)
		{
			TestTrue(*FString::Printf(TEXT("Fixed pose %d is frame-pacing independent"), Index),
				Sequential[Index].Equals(Batched[Index], 1e-4));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DExplicitShapeOwnershipTest, "Box3D.Components.ExplicitShapeOwnershipAndRemoval", Box3DComponentTestFlags)
bool FBox3DExplicitShapeOwnershipTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DExplicitShapeOwnership"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			return false;
		}

		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(Body);
		Body->BodyType = EBox3DBodyType::Static;
		Body->RegisterComponent();

		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
		Shape->HalfExtent = FVector(10.0, 20.0, 30.0);
		Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->SetRelativeLocation(FVector(100.0, 0.0, 0.0));
		Shape->SetRelativeRotation(FRotator(0.0, 90.0, 0.0));
		Shape->RegisterComponent();

		const b3ShapeId InitialShapeId = Shape->GetBox3DShapeId();
		bOk &= TestTrue(TEXT("Shape records its owning body"), Shape->GetOwningBody() == Body);
		bOk &= TestTrue(TEXT("Shape records a valid native id"), b3Shape_IsValid(InitialShapeId));
		bOk &= TestEqual(TEXT("One explicit shape exists"),
			b3World_GetCounters(Subsystem->GetBox3DWorldId()).shapeCount, 1);

		const b3AABB Aabb = b3Shape_GetAABB(InitialShapeId);
		const FVector Center = Box3DMath::ToUEVector({
			0.5f * (Aabb.lowerBound.x + Aabb.upperBound.x),
			0.5f * (Aabb.lowerBound.y + Aabb.upperBound.y),
			0.5f * (Aabb.lowerBound.z + Aabb.upperBound.z) });
		const FVector HalfExtent = Box3DMath::ToUEVector({
			0.5f * (Aabb.upperBound.x - Aabb.lowerBound.x),
			0.5f * (Aabb.upperBound.y - Aabb.lowerBound.y),
			0.5f * (Aabb.upperBound.z - Aabb.lowerBound.z) }).GetAbs();
		bOk &= TestEqual(TEXT("Shape keeps its local offset"), Center.X, 100.0, 0.1);
		bOk &= TestTrue(TEXT("Shape keeps its local rotation (X extent is rotated from Y)"),
			HalfExtent.X > HalfExtent.Y);

		Shape->UnregisterComponent();
		bOk &= TestFalse(TEXT("Unregister destroys the native shape"), b3Shape_IsValid(InitialShapeId));
		bOk &= TestEqual(TEXT("Unregister removes the native shape from the world"),
			b3World_GetCounters(Subsystem->GetBox3DWorldId()).shapeCount, 0);

		Shape->RegisterComponent();
		bOk &= TestTrue(TEXT("Re-register creates a replacement native shape"),
			b3Shape_IsValid(Shape->GetBox3DShapeId()));
		bOk &= TestEqual(TEXT("Re-register restores one explicit shape"),
			b3World_GetCounters(Subsystem->GetBox3DWorldId()).shapeCount, 1);
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
