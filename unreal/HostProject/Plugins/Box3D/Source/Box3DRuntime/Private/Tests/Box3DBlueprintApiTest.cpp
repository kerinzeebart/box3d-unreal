// Copyright 2026 kerinzeebart. All Rights Reserved.

// Blueprint runtime-physics API: impulses, velocity get/set, and world ray
// casts on UBox3DBodyComponent / UBox3DWorldSubsystem. Exercises the UE<->Box3D
// conversions on the way in and out (a wrong scale/sign here fails the asserts,
// complementing the pure Box3D.Math/Functional handedness tests).

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DContactTestListener.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags Box3DBpApiTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	// A ticked transient game world (subsystem present, play begun so bodies are
	// created at RegisterComponent). Mirrors Box3DComponentTest's setup.
	UWorld* MakeGameWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	void DestroyGameWorld(UWorld* World)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}

	// Dynamic box body (0.5 m cube -> 125 kg at water density) at Location.
	UBox3DBodyComponent* MakeBoxBody(UWorld* World, const FVector& Location, EBox3DBodyType Type)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(Body);
		Body->BodyType = Type;
		Body->SetWorldLocation(Location);
		Body->RegisterComponent();
		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
		Shape->HalfExtent = FVector(25.0, 25.0, 25.0);
		Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();
		return Body;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DImpulseTest, "Box3D.BlueprintApi.AddImpulseSetsVelocity", Box3DBpApiTestFlags)
bool FBox3DImpulseTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeGameWorld(TEXT("Box3DBpImpulse"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			UBox3DBodyComponent* Body = MakeBoxBody(World, FVector(0, 0, 100.0), EBox3DBodyType::Dynamic);
			bOk &= TestTrue(TEXT("Body valid"), Body->HasValidBody());

			const float Mass = Body->GetBodyMass();
			bOk &= TestTrue(TEXT("Mass ~125 kg for 0.5 m cube"), FMath::IsNearlyEqual(Mass, 125.0f, 1.0f));

			// Impulse straight up: instantaneous dv = impulse / mass (cm/s), no tick.
			const float ImpulseZ = 100.0f * Mass; // aim for dv = 100 cm/s
			Body->AddImpulse(FVector(0, 0, ImpulseZ), true);
			const FVector V = Body->GetLinearVelocity();
			bOk &= TestTrue(TEXT("Impulse produced ~100 cm/s up"), FMath::IsNearlyEqual(V.Z, 100.0f, 1.0f));
			bOk &= TestTrue(TEXT("No lateral velocity"), FMath::IsNearlyZero(V.X, 1.0) && FMath::IsNearlyZero(V.Y, 1.0));
		}
	}
	DestroyGameWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DVelocityRoundTripTest, "Box3D.BlueprintApi.LinearVelocityRoundTrip", Box3DBpApiTestFlags)
bool FBox3DVelocityRoundTripTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeGameWorld(TEXT("Box3DBpVel"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			UBox3DBodyComponent* Body = MakeBoxBody(World, FVector(0, 0, 100.0), EBox3DBodyType::Dynamic);
			// Asymmetric vector so a dropped/mirrored axis would be caught.
			const FVector Set(150.0, -220.0, 330.0);
			Body->SetLinearVelocity(Set);
			const FVector Got = Body->GetLinearVelocity();
			bOk &= TestTrue(TEXT("Linear velocity round-trips"), Got.Equals(Set, 0.5));
		}
	}
	DestroyGameWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DAngularVelocityTest, "Box3D.BlueprintApi.AngularVelocityRoundTrip", Box3DBpApiTestFlags)
bool FBox3DAngularVelocityTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeGameWorld(TEXT("Box3DBpAng"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			UBox3DBodyComponent* Body = MakeBoxBody(World, FVector(0, 0, 100.0), EBox3DBodyType::Dynamic);
			const FVector Set(0.5, -1.5, 2.5); // rad/s, asymmetric
			Body->SetAngularVelocity(Set);
			const FVector Got = Body->GetAngularVelocity();
			bOk &= TestTrue(TEXT("Angular velocity round-trips (rad/s)"), Got.Equals(Set, 0.01));
		}
	}
	DestroyGameWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DRaycastHitTest, "Box3D.BlueprintApi.RaycastHitsBody", Box3DBpApiTestFlags)
bool FBox3DRaycastHitTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeGameWorld(TEXT("Box3DBpRayHit"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			// Static slab: half-extent (5000,5000,50) at Z=-50 -> top surface at Z=0.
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

			FBox3DHitResult Hit;
			const bool bHit = Subsystem->LineTraceSingle(FVector(0, 0, 200.0), FVector(0, 0, -100.0), Hit);
			bOk &= TestTrue(TEXT("Ray hit the slab"), bHit && Hit.bBlockingHit);
			bOk &= TestEqual(TEXT("Impact at slab top Z=0"), Hit.ImpactPoint.Z, 0.0, 1.0);
			bOk &= TestTrue(TEXT("Normal points up"), Hit.ImpactNormal.Z > 0.9);
			bOk &= TestEqual(TEXT("Distance from Z=200 to Z=0"), Hit.Distance, 200.0f, 1.0f);
			bOk &= TestTrue(TEXT("Hit actor resolved"), Hit.HitActor.Get() == GroundActor);
			bOk &= TestTrue(TEXT("Hit component resolved"),
				Cast<UBox3DBodyComponent>(Hit.HitComponent.Get()) == GroundBody);
		}
	}
	DestroyGameWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DRaycastMissTest, "Box3D.BlueprintApi.RaycastMissReturnsNoHit", Box3DBpApiTestFlags)
bool FBox3DRaycastMissTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeGameWorld(TEXT("Box3DBpRayMiss"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			// One small body at origin; cast a ray far away from it.
			MakeBoxBody(World, FVector(0, 0, 0.0), EBox3DBodyType::Static);
			FBox3DHitResult Hit;
			const bool bHit = Subsystem->LineTraceSingle(FVector(10000.0, 10000.0, 500.0), FVector(10000.0, 10000.0, 300.0), Hit);
			bOk &= TestFalse(TEXT("Ray into empty space misses"), bHit);
			bOk &= TestFalse(TEXT("OutHit reports no blocking hit"), Hit.bBlockingHit);
		}
	}
	DestroyGameWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DAngularImpulseEquivalenceTest, "Box3D.BlueprintApi.AngularImpulseEquivalence", Box3DBpApiTestFlags)
bool FBox3DAngularImpulseEquivalenceTest::RunTest(const FString& Parameters)
{
	// Rigorous check of the torque/angular-impulse conversion (which carries a
	// length^2 scale that a naive wrapper would get wrong by 1e4). A linear
	// impulse J applied at offset r imparts angular impulse r x J about the
	// center. So AddImpulseAtLocation(J, center+r) -- which uses only the
	// already-verified linear conversions -- must produce the SAME angular
	// velocity as AddAngularImpulse(r x J). If ToB3AngularImpulse has the wrong
	// sign or scale, the two diverge.
	UWorld* World = MakeGameWorld(TEXT("Box3DBpAngImp"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			const FVector J(500.0, 0.0, 0.0);     // linear impulse, kg*cm/s
			const FVector R(0.0, 30.0, 0.0);      // offset from center, cm

			// Body A: off-center linear impulse (ground truth via verified path).
			UBox3DBodyComponent* A = MakeBoxBody(World, FVector(0, 0, 100.0), EBox3DBodyType::Dynamic);
			A->AddImpulseAtLocation(J, FVector(0, 0, 100.0) + R, true);
			const FVector AngVelA = A->GetAngularVelocity();

			// Body B (identical, placed apart): equivalent angular impulse r x J.
			UBox3DBodyComponent* B = MakeBoxBody(World, FVector(1000.0, 0, 100.0), EBox3DBodyType::Dynamic);
			B->AddAngularImpulse(FVector::CrossProduct(R, J), true);
			const FVector AngVelB = B->GetAngularVelocity();

			bOk &= TestTrue(TEXT("Angular velocity is non-trivial"), AngVelB.Size() > 0.1);
			bOk &= TestTrue(TEXT("AddAngularImpulse matches off-center impulse (sign+scale)"),
				AngVelA.Equals(AngVelB, 1e-3));
		}
	}
	DestroyGameWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DTorqueTest, "Box3D.BlueprintApi.TorqueSpinsBody", Box3DBpApiTestFlags)
bool FBox3DTorqueTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeGameWorld(TEXT("Box3DBpTorque"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			UBox3DBodyComponent* Body = MakeBoxBody(World, FVector(0, 0, 100.0), EBox3DBodyType::Dynamic);
			// Constant +Z torque each step accumulates positive +Z spin.
			for (int32 i = 0; i < 30; ++i)
			{
				Body->AddTorque(FVector(0, 0, 5.0e6), true); // kg*cm^2/s^2
				Subsystem->Tick(1.0f / 60.0f);
			}
			const FVector W = Body->GetAngularVelocity();
			bOk &= TestTrue(TEXT("Torque produced +Z spin"), W.Z > 0.05);
			bOk &= TestTrue(TEXT("Spin is about Z"), FMath::Abs(W.Z) > 5.0 * FMath::Max(FMath::Abs(W.X), FMath::Abs(W.Y)));
		}
	}
	DestroyGameWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DContactEventTest, "Box3D.BlueprintApi.ContactBeginDelegate", Box3DBpApiTestFlags)
bool FBox3DContactEventTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeGameWorld(TEXT("Box3DBpContact"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			// Static slab with contact events, top surface at Z=0.
			AActor* GroundActor = World->SpawnActor<AActor>();
			UBox3DBodyComponent* GroundBody = NewObject<UBox3DBodyComponent>(GroundActor);
			GroundActor->SetRootComponent(GroundBody);
			GroundBody->BodyType = EBox3DBodyType::Static;
			GroundBody->SetWorldLocation(FVector(0, 0, -50.0));
			GroundBody->RegisterComponent();
			UBox3DBoxShapeComponent* Slab = NewObject<UBox3DBoxShapeComponent>(GroundActor);
			Slab->HalfExtent = FVector(5000.0, 5000.0, 50.0);
			Slab->bContactEvents = true;
			Slab->AttachToComponent(GroundBody, FAttachmentTransformRules::KeepRelativeTransform);
			Slab->RegisterComponent();

			// Dynamic box with contact events, dropped onto the slab.
			AActor* BoxActor = World->SpawnActor<AActor>();
			UBox3DBodyComponent* BoxBody = NewObject<UBox3DBodyComponent>(BoxActor);
			BoxActor->SetRootComponent(BoxBody);
			BoxBody->BodyType = EBox3DBodyType::Dynamic;
			BoxBody->SetWorldLocation(FVector(0, 0, 200.0));
			BoxBody->RegisterComponent();
			UBox3DBoxShapeComponent* BoxShape = NewObject<UBox3DBoxShapeComponent>(BoxActor);
			BoxShape->HalfExtent = FVector(25.0, 25.0, 25.0);
			BoxShape->bContactEvents = true;
			BoxShape->AttachToComponent(BoxBody, FAttachmentTransformRules::KeepRelativeTransform);
			BoxShape->RegisterComponent();

			UBox3DContactTestListener* Listener = NewObject<UBox3DContactTestListener>();
			Listener->AddToRoot(); // keep alive across ticks (no GC ref otherwise)
			BoxBody->OnBox3DContactBegin.AddDynamic(Listener, &UBox3DContactTestListener::OnBegin);

			// Fall from 175 cm of clearance takes ~0.6 s; 180 ticks (3 s) is ample.
			for (int32 i = 0; i < 180; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}

			bOk &= TestTrue(TEXT("Contact-begin delegate fired"), Listener->BeginCount >= 1);
			bOk &= TestTrue(TEXT("Other actor is the ground"),
				Listener->LastBeginOtherActor.Get() == GroundActor);

			Listener->RemoveFromRoot();
		}
	}
	DestroyGameWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DContactEndEventTest, "Box3D.BlueprintApi.ContactEndDelegate", Box3DBpApiTestFlags)
bool FBox3DContactEndEventTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeGameWorld(TEXT("Box3DBpContactEnd"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			// Static slab with contact events, top surface at Z=0.
			AActor* GroundActor = World->SpawnActor<AActor>();
			UBox3DBodyComponent* GroundBody = NewObject<UBox3DBodyComponent>(GroundActor);
			GroundActor->SetRootComponent(GroundBody);
			GroundBody->BodyType = EBox3DBodyType::Static;
			GroundBody->SetWorldLocation(FVector(0, 0, -50.0));
			GroundBody->RegisterComponent();
			UBox3DBoxShapeComponent* Slab = NewObject<UBox3DBoxShapeComponent>(GroundActor);
			Slab->HalfExtent = FVector(5000.0, 5000.0, 50.0);
			Slab->bContactEvents = true;
			Slab->AttachToComponent(GroundBody, FAttachmentTransformRules::KeepRelativeTransform);
			Slab->RegisterComponent();

			// Dynamic box with contact events, dropped onto the slab. Built
			// explicitly (not via MakeBoxBody) so bContactEvents is set on the
			// shape before body creation reads it.
			AActor* BoxActor = World->SpawnActor<AActor>();
			UBox3DBodyComponent* BoxBody = NewObject<UBox3DBodyComponent>(BoxActor);
			BoxActor->SetRootComponent(BoxBody);
			BoxBody->BodyType = EBox3DBodyType::Dynamic;
			BoxBody->SetWorldLocation(FVector(0, 0, 200.0));
			BoxBody->RegisterComponent();
			UBox3DBoxShapeComponent* BoxShape = NewObject<UBox3DBoxShapeComponent>(BoxActor);
			BoxShape->HalfExtent = FVector(25.0, 25.0, 25.0);
			BoxShape->bContactEvents = true;
			BoxShape->AttachToComponent(BoxBody, FAttachmentTransformRules::KeepRelativeTransform);
			BoxShape->RegisterComponent();

			UBox3DContactTestListener* Listener = NewObject<UBox3DContactTestListener>();
			Listener->AddToRoot();
			BoxBody->OnBox3DContactBegin.AddDynamic(Listener, &UBox3DContactTestListener::OnBegin);
			BoxBody->OnBox3DContactEnd.AddDynamic(Listener, &UBox3DContactTestListener::OnEnd);

			// Settle into resting contact: begin must fire against the ground.
			for (int32 i = 0; i < 180; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}
			bOk &= TestTrue(TEXT("Contact-begin fired while resting on the slab"), Listener->BeginCount >= 1);
			bOk &= TestTrue(TEXT("Begin OtherActor is the ground"),
				Listener->LastBeginOtherActor.Get() == GroundActor);
			bOk &= TestEqual(TEXT("No contact-end yet while still resting"), Listener->EndCount, 0);

			// Separate the pair: teleport the box far above the slab. The gizmo
			// write-back zeroes velocity, so it will not immediately fall back.
			BoxActor->SetActorLocation(FVector(0, 0, 2000.0));
			for (int32 i = 0; i < 5; ++i)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}

			bOk &= TestTrue(TEXT("Contact-end fired on separation"), Listener->EndCount >= 1);
			bOk &= TestTrue(TEXT("End OtherActor is the ground"),
				Listener->LastEndOtherActor.Get() == GroundActor);

			Listener->RemoveFromRoot();
		}
	}
	DestroyGameWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DAddForceTest, "Box3D.BlueprintApi.AddForceAccelerates", Box3DBpApiTestFlags)
bool FBox3DAddForceTest::RunTest(const FString& Parameters)
{
	// A constant force applied every fixed step for N steps must accelerate the
	// body to v = F/m * t, in the correct direction, with no cross-axis leakage.
	// Gravity is switched off so the applied force is the only influence.
	UWorld* World = MakeGameWorld(TEXT("Box3DBpAddForce"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			// Build the body with GravityScale=0 (read at creation), no ground.
			AActor* Actor = World->SpawnActor<AActor>();
			UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
			Actor->SetRootComponent(Body);
			Body->BodyType = EBox3DBodyType::Dynamic;
			Body->GravityScale = 0.0f;
			Body->SetWorldLocation(FVector(0, 0, 500.0));
			Body->RegisterComponent();
			UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
			Shape->HalfExtent = FVector(25.0, 25.0, 25.0);
			Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
			Shape->RegisterComponent();

			bOk &= TestTrue(TEXT("Body valid"), Body->HasValidBody());
			const float Mass = Body->GetBodyMass();
			bOk &= TestTrue(TEXT("Mass ~125 kg for 0.5 m cube"), FMath::IsNearlyEqual(Mass, 125.0f, 1.0f));

			// Asymmetric force so a dropped/mirrored/leaked axis would be caught.
			const FVector Force(300000.0, -500000.0, 200000.0); // kg*cm/s^2
			const float Dt = 1.0f / 60.0f;
			const int32 N = 60;
			for (int32 i = 0; i < N; ++i)
			{
				Body->AddForce(Force, true);
				Subsystem->Tick(Dt);
			}

			// Impulse accumulated = Force * N * Dt; v = that / mass.
			const FVector ExpectedV = Force * (N * Dt) / Mass;
			const FVector V = Body->GetLinearVelocity();

			bOk &= TestEqual(TEXT("vX matches F/m*t"), (double)V.X, (double)ExpectedV.X, 30.0);
			bOk &= TestEqual(TEXT("vY matches F/m*t"), (double)V.Y, (double)ExpectedV.Y, 50.0);
			bOk &= TestEqual(TEXT("vZ matches F/m*t"), (double)V.Z, (double)ExpectedV.Z, 30.0);
			bOk &= TestTrue(TEXT("Direction correct: +X, -Y, +Z"),
				V.X > 0.0 && V.Y < 0.0 && V.Z > 0.0);
		}
	}
	DestroyGameWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
