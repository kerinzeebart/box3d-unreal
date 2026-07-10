// Copyright 2026 kerinzeebart. All Rights Reserved.

// Revolute (hinge) joint: a dynamic body pinned to a static anchor by a hinge
// stays at the pivot radius instead of free-falling. Exercises the two-body
// wiring, lazy creation, and frame conversion in UBox3DJointComponent.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DDistanceJointComponent.h"
#include "Box3DRevoluteJointComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags Box3DJointTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	UBox3DBodyComponent* MakeJointBody(UWorld* World, const FVector& Location, EBox3DBodyType Type)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(Body);
		Body->BodyType = Type;
		Body->SetWorldLocation(Location);
		Body->RegisterComponent();
		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
		Shape->HalfExtent = FVector(20.0, 20.0, 20.0);
		Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();
		return Body;
	}

	// Create a distance-joint component anchored at OwnerBody's origin (identity
	// relative transform), NOT yet registered so the caller can set properties and
	// ConnectedActor first. anchor A = OwnerBody origin; anchor B = the connected
	// body's origin (see the component's anchor-convention comment).
	UBox3DDistanceJointComponent* MakeDistanceJoint(UBox3DBodyComponent* OwnerBody)
	{
		UBox3DDistanceJointComponent* Joint = NewObject<UBox3DDistanceJointComponent>(OwnerBody->GetOwner());
		Joint->AttachToComponent(OwnerBody, FAttachmentTransformRules::KeepRelativeTransform);
		Joint->SetRelativeLocation(FVector::ZeroVector);
		return Joint;
	}

	UWorld* MakeJointTestWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DRevoluteJointTest, "Box3D.Joints.RevoluteHingePins", Box3DJointTestFlags)
bool FBox3DRevoluteJointTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DJointTest"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			// Static anchor at the origin; dynamic body 100 cm to the +X side.
			UBox3DBodyComponent* Anchor = MakeJointBody(World, FVector(0, 0, 0), EBox3DBodyType::Static);
			UBox3DBodyComponent* Swing = MakeJointBody(World, FVector(100.0, 0, 0), EBox3DBodyType::Dynamic);

			// Hinge (local Z axis) at the world origin, connecting Swing to Anchor.
			UBox3DRevoluteJointComponent* Joint = NewObject<UBox3DRevoluteJointComponent>(Swing->GetOwner());
			Joint->AttachToComponent(Swing, FAttachmentTransformRules::KeepRelativeTransform);
			Joint->SetRelativeLocation(FVector(-100.0, 0, 0)); // world (0,0,0), the pivot
			Joint->ConnectedActor = Anchor->GetOwner();
			Joint->RegisterComponent(); // BeginPlay: both bodies exist -> joint created now

			bOk &= TestTrue(TEXT("Joint created on registration"), Joint->HasValidJoint());

			for (int32 i = 0; i < 120; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}

			// With the hinge axis on Z and the pivot at the origin, gravity (down
			// Z) torques about Y, which the hinge resists -- the body cannot fall.
			// Without the joint it would have dropped ~2 m in 2 s.
			const FVector End = Swing->GetComponentLocation();
			bOk &= TestTrue(TEXT("Swing body stayed pinned near its start (did not free-fall)"),
				End.Equals(FVector(100.0, 0, 0), 5.0));
			bOk &= TestTrue(TEXT("Anchor stayed at origin"), Anchor->GetComponentLocation().Equals(FVector::ZeroVector, 1e-2));
		}
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DScaledJointTest, "Box3D.Joints.ScaledBodyPivot", Box3DJointTestFlags)
bool FBox3DScaledJointTest::RunTest(const FString& Parameters)
{
	// Regression: the joint pivot must be honored on a SCALED actor (a door is a
	// scaled cube). Box3D bodies are unit-scale, so the frame math must ignore
	// the driven component's scale. Before the fix, a scaled body's anchor was
	// divided by its scale, the two bodies' anchors disagreed, and the solver
	// dragged the body off its placed position.
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DScaledJoint"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			UBox3DBodyComponent* Anchor = MakeJointBody(World, FVector(0, 0, 0), EBox3DBodyType::Static);
			UBox3DBodyComponent* Swing = MakeJointBody(World, FVector(100.0, 0, 0), EBox3DBodyType::Dynamic);
			Swing->SetWorldScale3D(FVector(2.0, 2.0, 2.0)); // the door-is-scaled case

			// Hinge at the world origin (Z axis), connecting the scaled Swing to
			// the Anchor. relativeLocation -50 on a scale-2 parent lands at world 0.
			UBox3DRevoluteJointComponent* Joint = NewObject<UBox3DRevoluteJointComponent>(Swing->GetOwner());
			Joint->AttachToComponent(Swing, FAttachmentTransformRules::KeepRelativeTransform);
			Joint->SetRelativeLocation(FVector(-50.0, 0, 0));
			Joint->ConnectedActor = Anchor->GetOwner();
			Joint->RegisterComponent();
			bOk &= TestTrue(TEXT("Joint created"), Joint->HasValidJoint());

			for (int32 i = 0; i < 60; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}

			// Pinned at the origin via the Z hinge, the scaled body cannot fall
			// and must remain at its placed position — the pivot was honored.
			bOk &= TestTrue(TEXT("Scaled body stayed at its placed position (pivot honored)"),
				Swing->GetComponentLocation().Equals(FVector(100.0, 0, 0), 5.0));
		}
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DRevoluteLimitTest, "Box3D.Joints.RevoluteLimit", Box3DJointTestFlags)
bool FBox3DRevoluteLimitTest::RunTest(const FString& Parameters)
{
	// A hinge with a [0, 90] deg limit, pushed with +Z angular velocity (UE),
	// must swing OPEN toward +90 and stop there. This validates both that the
	// limit engages and that the UE->Box3D angle sign is mapped correctly: a
	// wrong sign would block the body at 0 (limit on the wrong side); no limit
	// would let it spin past 90.
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DRevoluteLimit"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			// Anchor and swing share the origin so the hinge pivot is at the
			// swing body's CENTER — spinning it about the pivot needs no linear
			// velocity, so the joint doesn't bleed the spin (a body offset from
			// its pivot would need matching linear velocity, which we can't seed).
			UBox3DBodyComponent* Anchor = MakeJointBody(World, FVector(0, 0, 0), EBox3DBodyType::Static);

			AActor* SwingActor = World->SpawnActor<AActor>();
			UBox3DBodyComponent* Swing = NewObject<UBox3DBodyComponent>(SwingActor);
			SwingActor->SetRootComponent(Swing);
			Swing->BodyType = EBox3DBodyType::Dynamic;
			Swing->SetWorldLocation(FVector(0, 0, 0));
			Swing->InitialAngularVelocity = FVector(0, 0, 3.0); // rad/s about +Z (UE)
			Swing->RegisterComponent();
			UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(SwingActor);
			Shape->HalfExtent = FVector(60.0, 10.0, 10.0); // an off-center-mass slab
			Shape->AttachToComponent(Swing, FAttachmentTransformRules::KeepRelativeTransform);
			Shape->RegisterComponent();

			UBox3DRevoluteJointComponent* Joint = NewObject<UBox3DRevoluteJointComponent>(SwingActor);
			Joint->AttachToComponent(Swing, FAttachmentTransformRules::KeepRelativeTransform);
			Joint->SetRelativeLocation(FVector::ZeroVector); // pivot at the body center
			Joint->ConnectedActor = Anchor->GetOwner();
			Joint->bEnableLimit = true;
			Joint->LowerAngle = -10.0f;
			Joint->UpperAngle = 60.0f;
			Joint->RegisterComponent();
			bOk &= TestTrue(TEXT("Joint created"), Joint->HasValidJoint());

			for (int32 i = 0; i < 120; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}

			// +Z spin drives the hinge toward the +60 upper limit, where it stops.
			// The Box3D angle equals the UE yaw (direct mapping), so yaw ~ +60.
			const double Yaw = Swing->GetComponentRotation().Yaw;
			bOk &= TestTrue(TEXT("Hinge opened to the +60 upper limit and held (50 < yaw < 70)"),
				Yaw > 50.0 && Yaw < 70.0);
		}
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DDistanceRigidHoldTest, "Box3D.Joints.DistanceRigidHold", Box3DJointTestFlags)
bool FBox3DDistanceRigidHoldTest::RunTest(const FString& Parameters)
{
	// A dynamic body hung from a static anchor by a RIGID (non-spring) distance
	// joint settles at the rest length below the anchor and does not free-fall.
	UWorld* World = MakeJointTestWorld(TEXT("Box3DDistanceRigidHold"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			UBox3DBodyComponent* Anchor = MakeJointBody(World, FVector(0, 0, 0), EBox3DBodyType::Static);
			UBox3DBodyComponent* Hang = MakeJointBody(World, FVector(0, 0, -200.0), EBox3DBodyType::Dynamic);

			// Joint on the hanging body; RestLength 0 derives the 200 cm separation.
			UBox3DDistanceJointComponent* Joint = MakeDistanceJoint(Hang);
			Joint->ConnectedActor = Anchor->GetOwner();
			Joint->RegisterComponent();
			bOk &= TestTrue(TEXT("Rigid distance joint created"), Joint->HasValidJoint());

			for (int32 i = 0; i < 180; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}

			const double Dist = FVector::Dist(Hang->GetComponentLocation(), Anchor->GetComponentLocation());
			bOk &= TestTrue(TEXT("Body held at ~200 cm rest length (rigid, no free-fall)"),
				FMath::Abs(Dist - 200.0) < 20.0);
			// Free fall for 3 s would drop it well past -400 cm.
			bOk &= TestTrue(TEXT("Body did not free-fall"), Hang->GetComponentLocation().Z > -400.0);
		}
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DDistanceSpringSagsTest, "Box3D.Joints.DistanceSpringSags", Box3DJointTestFlags)
bool FBox3DDistanceSpringSagsTest::RunTest(const FString& Parameters)
{
	// A soft spring distance joint sags below its rest length under gravity, and a
	// stiffer spring sags less. Comparative (not exact-value) assertion.
	auto SettledLength = [this](const TCHAR* WorldName, float Hertz) -> double
	{
		UWorld* World = MakeJointTestWorld(WorldName);
		double Result = -1.0;
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (Subsystem)
		{
			UBox3DBodyComponent* Anchor = MakeJointBody(World, FVector(0, 0, 0), EBox3DBodyType::Static);
			UBox3DBodyComponent* Hang = MakeJointBody(World, FVector(0, 0, -200.0), EBox3DBodyType::Dynamic);

			UBox3DDistanceJointComponent* Joint = MakeDistanceJoint(Hang);
			Joint->ConnectedActor = Anchor->GetOwner();
			Joint->RestLength = 200.0f; // fixed rest length for a fair comparison
			Joint->bEnableSpring = true;
			Joint->SpringHertz = Hertz;
			Joint->SpringDampingRatio = 0.7f;
			Joint->RegisterComponent();

			for (int32 i = 0; i < 300; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}
			Result = FVector::Dist(Hang->GetComponentLocation(), Anchor->GetComponentLocation());
		}
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return Result;
	};

	const double SoftLength = SettledLength(TEXT("Box3DDistanceSpringSoft"), 1.0f);
	const double StiffLength = SettledLength(TEXT("Box3DDistanceSpringStiff"), 8.0f);

	bool bOk = true;
	bOk &= TestTrue(TEXT("Soft spring sags past the 200 cm rest length"), SoftLength > 210.0);
	bOk &= TestTrue(TEXT("Stiffer spring sags less than the soft spring"), StiffLength + 5.0 < SoftLength);
	bOk &= TestTrue(TEXT("Stiff spring still stretches at least a little"), StiffLength > 200.0);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DDistanceMotorReelsTest, "Box3D.Joints.DistanceMotorReels", Box3DJointTestFlags)
bool FBox3DDistanceMotorReelsTest::RunTest(const FString& Parameters)
{
	// The winch: a motorized distance joint with a reel-in speed shortens the
	// anchor-to-body distance over time toward MinLength, lifting the load.
	UWorld* World = MakeJointTestWorld(TEXT("Box3DDistanceMotorReels"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			// Winch mount = static anchor (owner); the cargo hangs 300 cm below.
			UBox3DBodyComponent* Winch = MakeJointBody(World, FVector(0, 0, 0), EBox3DBodyType::Static);
			UBox3DBodyComponent* Cargo = MakeJointBody(World, FVector(0, 0, -300.0), EBox3DBodyType::Dynamic);

			UBox3DDistanceJointComponent* Joint = MakeDistanceJoint(Winch);
			Joint->ConnectedActor = Cargo->GetOwner();
			Joint->bEnableLimit = true;
			Joint->MinLength = 100.0f;
			Joint->MaxLength = 400.0f;
			Joint->bEnableMotor = true;
			Joint->MotorSpeed = -100.0f;      // reel IN at 100 cm/s
			Joint->MaxMotorForce = 50000.0f;  // easily lifts a ~64 kg crate
			Joint->RegisterComponent();
			bOk &= TestTrue(TEXT("Motorized distance joint created"), Joint->HasValidJoint());

			const double StartLength = Joint->GetCurrentLength();
			bOk &= TestTrue(TEXT("Cable starts near the 300 cm hang length"), FMath::Abs(StartLength - 300.0) < 20.0);

			for (int32 i = 0; i < 240; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}

			const double EndLength = Joint->GetCurrentLength();
			bOk &= TestTrue(TEXT("Winch reeled the cable in (length decreased)"), EndLength < StartLength - 50.0);
			bOk &= TestTrue(TEXT("Winch reeled in toward the MinLength limit"), EndLength < 150.0);
		}
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DRuntimeAttachDetachTest, "Box3D.Joints.RuntimeAttachDetach", Box3DJointTestFlags)
bool FBox3DRuntimeAttachDetachTest::RunTest(const FString& Parameters)
{
	// Runtime attach/detach on the joint base: spawn bodies mid-sim, AttachTo to
	// form the joint (body stops falling relative to the anchor), Detach to let it
	// free-fall again, then re-AttachTo.
	UWorld* World = MakeJointTestWorld(TEXT("Box3DRuntimeAttachDetach"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			// Simulation already running for a few steps before anything spawns.
			for (int32 i = 0; i < 5; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}

			UBox3DBodyComponent* Anchor = MakeJointBody(World, FVector(0, 0, 0), EBox3DBodyType::Static);
			UBox3DBodyComponent* Hang = MakeJointBody(World, FVector(0, 0, -200.0), EBox3DBodyType::Dynamic);

			// Registered with NO ConnectedActor: no joint forms yet.
			UBox3DDistanceJointComponent* Joint = MakeDistanceJoint(Hang);
			Joint->RegisterComponent();
			bOk &= TestTrue(TEXT("No joint before AttachTo"), !Joint->HasValidJoint());

			// Attach at runtime -> rigid joint holds the 200 cm separation.
			const bool bAttached = Joint->AttachTo(Anchor->GetOwner());
			bOk &= TestTrue(TEXT("AttachTo reports success"), bAttached);
			bOk &= TestTrue(TEXT("Joint formed after AttachTo"), Joint->HasValidJoint());

			for (int32 i = 0; i < 120; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}
			const double HeldDist = FVector::Dist(Hang->GetComponentLocation(), Anchor->GetComponentLocation());
			bOk &= TestTrue(TEXT("Attached body held near 200 cm (not free-falling)"), FMath::Abs(HeldDist - 200.0) < 25.0);
			const double ZBeforeDetach = Hang->GetComponentLocation().Z;

			// Detach -> body free-falls again.
			Joint->Detach();
			bOk &= TestTrue(TEXT("Joint destroyed after Detach"), !Joint->HasValidJoint());
			for (int32 i = 0; i < 120; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}
			bOk &= TestTrue(TEXT("Detached body free-fell well below its held height"),
				Hang->GetComponentLocation().Z < ZBeforeDetach - 100.0);

			// Re-attach -> a new rigid joint holds the (now larger) separation.
			const bool bReattached = Joint->AttachTo(Anchor->GetOwner());
			bOk &= TestTrue(TEXT("Re-AttachTo reports success"), bReattached);
			bOk &= TestTrue(TEXT("Joint formed again after re-AttachTo"), Joint->HasValidJoint());

			const double DistAfterReattach = FVector::Dist(Hang->GetComponentLocation(), Anchor->GetComponentLocation());
			for (int32 i = 0; i < 60; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}
			const double DistHeldAgain = FVector::Dist(Hang->GetComponentLocation(), Anchor->GetComponentLocation());
			bOk &= TestTrue(TEXT("Re-attached joint holds the distance (no continued free-fall)"),
				FMath::Abs(DistHeldAgain - DistAfterReattach) < 50.0);
		}
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
