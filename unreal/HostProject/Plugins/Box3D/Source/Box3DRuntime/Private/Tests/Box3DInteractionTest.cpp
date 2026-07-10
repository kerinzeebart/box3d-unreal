// Copyright 2026 kerinzeebart. All Rights Reserved.

// Simulate-mode interaction tests: UBox3DWorldSubsystem::ShootProjectile and
// the grab/drag scheme (kinematic mouse body + motor joint) ported from the
// upstream samples host, exercised in a real (transient, ticked) game world.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DSphereShapeComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags Box3DInteractionTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	UWorld* CreateInteractionTestWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	void DestroyInteractionTestWorld(UWorld* World)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DShootProjectileTest, "Box3D.Interaction.ShootProjectile", Box3DInteractionTestFlags)
bool FBox3DShootProjectileTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateInteractionTestWorld(TEXT("Box3DShootTest"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		bOk &= TestNotNull(TEXT("Subsystem exists for game world"), Subsystem);
		if (Subsystem)
		{
			// Empty world: fire +X from 200 cm up and let it fly ballistically.
			ABox3DBodyActor* Projectile = Subsystem->ShootProjectile(FVector(0, 0, 200.0), FVector(1, 0, 0));
			bOk &= TestNotNull(TEXT("ShootProjectile returned an actor"), Projectile);
			if (Projectile)
			{
				bOk &= TestTrue(TEXT("Projectile body valid after spawn"), Projectile->GetBodyComponent()->HasValidBody());
				bOk &= TestTrue(TEXT("Projectile body is a bullet"), Projectile->GetBodyComponent()->bIsBullet);

				const double StartX = Projectile->GetActorLocation().X;
				for (int32 i = 0; i < 30; ++i)
				{
					Subsystem->Tick(1.0f / 60.0f);
				}
				// 2000 cm/s for 0.5 s = 1000 cm of travel; demand at least half.
				bOk &= TestTrue(TEXT("Projectile travelled +X by > 500 cm"),
					Projectile->GetActorLocation().X > StartX + 500.0);
			}
		}
	}

	DestroyInteractionTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DGrabAndDragTest, "Box3D.Interaction.GrabAndDrag", Box3DInteractionTestFlags)
bool FBox3DGrabAndDragTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateInteractionTestWorld(TEXT("Box3DGrabTest"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyInteractionTestWorld(World);
			return false;
		}

		// Static slab with its top surface at Z=0.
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

		// Dynamic sphere (r=25) resting at the origin: top of the ball at Z=50.
		AActor* BallActor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* BallBody = NewObject<UBox3DBodyComponent>(BallActor);
		BallActor->SetRootComponent(BallBody);
		BallBody->BodyType = EBox3DBodyType::Dynamic;
		BallBody->SetWorldLocation(FVector(0, 0, 25.0));
		BallBody->RegisterComponent();
		UBox3DSphereShapeComponent* BallShape = NewObject<UBox3DSphereShapeComponent>(BallActor);
		BallShape->Radius = 25.0f;
		BallShape->AttachToComponent(BallBody, FAttachmentTransformRules::KeepRelativeTransform);
		BallShape->RegisterComponent();

		for (int32 i = 0; i < 120; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		bOk &= TestTrue(TEXT("Ball settled near the origin"), BallBody->GetComponentLocation().Z < 30.0);
		bOk &= TestFalse(TEXT("Not grabbing before TryGrabBody"), Subsystem->IsGrabbing());

		// A ray that only reaches static geometry must not start a grab.
		bOk &= TestFalse(TEXT("Grabbing a static body fails"),
			Subsystem->TryGrabBody(FVector(1000.0, 1000.0, 300.0), FVector(0, 0, -600.0)));

		// Straight down onto the ball: hits its top (Z=50) at fraction ~250/600.
		bOk &= TestTrue(TEXT("TryGrabBody hits the dynamic ball"),
			Subsystem->TryGrabBody(FVector(0, 0, 300.0), FVector(0, 0, -600.0)));
		bOk &= TestTrue(TEXT("IsGrabbing after successful grab"), Subsystem->IsGrabbing());

		// Move the ray origin +200 cm in X: the drag target follows at the same
		// fraction, so the motor spring pulls the ball sideways. The spring is
		// soft (7.5 Hz, force-capped), so assert direction, not exact position.
		Subsystem->UpdateGrab(FVector(200.0, 0, 300.0), FVector(0, 0, -600.0));
		for (int32 i = 0; i < 90; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		bOk &= TestTrue(TEXT("Ball dragged toward +X (X > 50 cm)"), BallBody->GetComponentLocation().X > 50.0);

		Subsystem->ReleaseGrab();
		bOk &= TestFalse(TEXT("Not grabbing after ReleaseGrab"), Subsystem->IsGrabbing());

		for (int32 i = 0; i < 60; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		bOk &= TestTrue(TEXT("Ball body still valid after release"), BallBody->HasValidBody());
	}

	DestroyInteractionTestWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
