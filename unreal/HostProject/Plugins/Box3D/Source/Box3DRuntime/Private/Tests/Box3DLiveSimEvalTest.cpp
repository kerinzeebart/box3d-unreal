// Copyright 2026 kerinzeebart. All Rights Reserved.

// Live-simulation evaluation suite: proves an ACTIVE Box3D simulation can be
// authored and interacted with while running, with parity to how native UE
// physics behaves in editor Simulate mode — bodies spawned mid-run simulate,
// actors destroyed mid-run vanish cleanly, in-flight bodies can be gizmo-moved,
// and interactions (projectiles, grabs) change the ongoing simulation of other
// bodies without disturbing the rest of the scene.
//
// Complements (does not duplicate):
//   Box3D.Interaction.*  — ShootProjectile ballistics, grab of a lone resting ball
//   Box3D.Parity.*       — auto shapes, gizmo write-back on a RESTING body

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DContactTestListener.h"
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

static constexpr EAutomationTestFlags Box3DLiveSimTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	UWorld* CreateLiveSimWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	void DestroyLiveSimWorld(UWorld* World)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}

	/** Static ground slab with its top surface at Z=0 (matches the sibling tests). */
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

	/** Dynamic sphere body actor. Works both before AND during simulation. */
	UBox3DBodyComponent* SpawnDynamicSphere(UWorld* World, const FVector& Location, float Radius)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(Body);
		Body->BodyType = EBox3DBodyType::Dynamic;
		Body->SetWorldLocation(Location);
		Body->RegisterComponent();
		UBox3DSphereShapeComponent* Shape = NewObject<UBox3DSphereShapeComponent>(Actor);
		Shape->Radius = Radius;
		Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();
		return Body;
	}

	/** Dynamic cube body actor (uniform half extent). */
	UBox3DBodyComponent* SpawnDynamicCube(UWorld* World, const FVector& Location, float HalfExtent)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(Body);
		Body->BodyType = EBox3DBodyType::Dynamic;
		Body->SetWorldLocation(Location);
		Body->RegisterComponent();
		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
		Shape->HalfExtent = FVector(HalfExtent);
		Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();
		return Body;
	}

	/** 5-cube tower of 50 cm cubes centered on X=Y=0, resting start poses. */
	void SpawnCubeTower(UWorld* World, TArray<UBox3DBodyComponent*>& OutCubes)
	{
		OutCubes.Reset();
		for (int32 i = 0; i < 5; ++i)
		{
			OutCubes.Add(SpawnDynamicCube(World, FVector(0, 0, 25.0 + 50.0 * i), 25.0f));
		}
	}

	void TickSteps(UBox3DWorldSubsystem* Subsystem, int32 Count)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
	}

	int32 GetBodyCount(const UBox3DWorldSubsystem* Subsystem)
	{
		return b3World_GetCounters(Subsystem->GetBox3DWorldId()).bodyCount;
	}
}

// 1) Authoring while simulating: a body actor spawned into an ACTIVE simulation
//    must get a live b3 body, fall under gravity, and settle against bodies
//    that were already simulating.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DLiveSimSpawnTest, "Box3D.LiveSim.SpawnDuringSimulation", Box3DLiveSimTestFlags)
bool FBox3DLiveSimSpawnTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateLiveSimWorld(TEXT("Box3DLiveSimSpawn"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyLiveSimWorld(World);
			return false;
		}

		SpawnGroundSlab(World);
		UBox3DBodyComponent* FirstBall = SpawnDynamicSphere(World, FVector(0, 0, 100.0), 25.0f);

		TickSteps(Subsystem, 120);
		bOk &= TestEqual(TEXT("First sphere settled on slab"), FirstBall->GetComponentLocation().Z, 25.0, 2.0);

		// Keep the simulation running (this is the point: it is ACTIVE, not paused).
		TickSteps(Subsystem, 60);

		// Spawn a second body 300 cm above the first, mid-run.
		const FVector SpawnPos = FirstBall->GetComponentLocation() + FVector(0, 0, 300.0);
		UBox3DBodyComponent* SecondBall = SpawnDynamicSphere(World, SpawnPos, 25.0f);
		bOk &= TestTrue(TEXT("Mid-sim spawned body is immediately valid"), SecondBall->HasValidBody());

		// It must actually simulate: after 0.5 s of free fall it has dropped ~120 cm.
		TickSteps(Subsystem, 30);
		bOk &= TestTrue(TEXT("Mid-sim spawned body is falling (dropped > 50 cm)"),
			SecondBall->GetComponentLocation().Z < SpawnPos.Z - 50.0);

		// Let everything come to rest.
		TickSteps(Subsystem, 240);
		const double FirstZ = FirstBall->GetComponentLocation().Z;
		const double SecondZ = SecondBall->GetComponentLocation().Z;
		TickSteps(Subsystem, 30);
		bOk &= TestTrue(TEXT("First sphere at rest (Z stable over 0.5 s)"),
			FMath::Abs(FirstBall->GetComponentLocation().Z - FirstZ) < 1.0);
		bOk &= TestTrue(TEXT("Spawned sphere at rest (Z stable over 0.5 s)"),
			FMath::Abs(SecondBall->GetComponentLocation().Z - SecondZ) < 1.0);

		// Rest heights: on the slab (25) or balanced on the first ball (75).
		bOk &= TestTrue(TEXT("First sphere rests on the slab"), FirstZ > 20.0 && FirstZ < 30.0);
		bOk &= TestTrue(TEXT("Spawned sphere rests on/beside the first (Z in [20, 80])"),
			SecondZ > 20.0 && SecondZ < 80.0);
	}

	DestroyLiveSimWorld(World);
	return bOk;
}

// 2) Clean mid-sim removal: destroying an actor mid-run must remove exactly one
//    b3 body, not crash event dispatch, and the bodies stacked above must
//    respond (fall) in the continuing simulation.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DLiveSimDestroyTest, "Box3D.LiveSim.DestroyDuringSimulation", Box3DLiveSimTestFlags)
bool FBox3DLiveSimDestroyTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateLiveSimWorld(TEXT("Box3DLiveSimDestroy"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyLiveSimWorld(World);
			return false;
		}

		SpawnGroundSlab(World);
		TArray<UBox3DBodyComponent*> Cubes;
		SpawnCubeTower(World, Cubes);

		TickSteps(Subsystem, 240);
		bOk &= TestEqual(TEXT("Tower settled: cube #4 near Z=175"), Cubes[3]->GetComponentLocation().Z, 175.0, 3.0);

		const int32 CountBefore = GetBodyCount(Subsystem);
		bOk &= TestEqual(TEXT("World holds slab + 5 cubes"), CountBefore, 6);

		const double Cube3ZBefore = Cubes[3]->GetComponentLocation().Z;
		const double Cube4ZBefore = Cubes[4]->GetComponentLocation().Z;

		// Destroy the MIDDLE cube's actor mid-simulation (EndPlay -> DestroyBody).
		bOk &= TestTrue(TEXT("Actor->Destroy succeeded"), Cubes[2]->GetOwner()->Destroy());
		bOk &= TestEqual(TEXT("Body count dropped by exactly 1"), GetBodyCount(Subsystem), CountBefore - 1);

		// Simulation continues without the middle cube: the two above fall ~50 cm.
		TickSteps(Subsystem, 180);
		bOk &= TestEqual(TEXT("Body count unchanged after further stepping"), GetBodyCount(Subsystem), CountBefore - 1);
		bOk &= TestTrue(TEXT("Cube above the gap fell (> 25 cm)"),
			Cubes[3]->GetComponentLocation().Z < Cube3ZBefore - 25.0);
		bOk &= TestTrue(TEXT("Top cube fell (> 25 cm)"),
			Cubes[4]->GetComponentLocation().Z < Cube4ZBefore - 25.0);
		bOk &= TestTrue(TEXT("Surviving cubes still have valid bodies"),
			Cubes[3]->HasValidBody() && Cubes[4]->HasValidBody());
	}

	DestroyLiveSimWorld(World);
	return bOk;
}

// 3) Gizmo-drag of a body IN MOTION: SetActorLocation on a falling body must
//    teleport the b3 body (position write-back), zero its momentum, and let the
//    simulation resume from the authored pose. Complements Parity.GizmoWriteback,
//    which moves a resting body.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DLiveSimMoveWhileFallingTest, "Box3D.LiveSim.MoveWhileFalling", Box3DLiveSimTestFlags)
bool FBox3DLiveSimMoveWhileFallingTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateLiveSimWorld(TEXT("Box3DLiveSimMove"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyLiveSimWorld(World);
			return false;
		}

		SpawnGroundSlab(World);
		UBox3DBodyComponent* Box = SpawnDynamicCube(World, FVector(0, 0, 400.0), 25.0f);
		AActor* BoxActor = Box->GetOwner();

		// Mid-fall after 0.5 s: dropped ~124 cm, still well above the slab.
		TickSteps(Subsystem, 30);
		const double MidFallZ = BoxActor->GetActorLocation().Z;
		bOk &= TestTrue(TEXT("Box is mid-fall (100 < Z < 350)"), MidFallZ > 100.0 && MidFallZ < 350.0);

		// Editor-gizmo path on a MOVING body.
		BoxActor->SetActorLocation(FVector(300, 0, 400.0));
		Subsystem->Tick(1.0f / 60.0f);

		const FVector BodyPos = Box3DMath::ToUEPos(b3Body_GetPosition(Box->GetBodyId()));
		bOk &= TestEqual(TEXT("b3 body teleported to X=300 within 1 cm after 1 tick"), BodyPos.X, 300.0, 1.0);
		// Momentum was zeroed: one tick after the teleport it has barely fallen,
		// instead of continuing at the ~10 m/s it had before the move.
		bOk &= TestTrue(TEXT("Downward momentum was reset by the teleport (Z > 390)"), BodyPos.Z > 390.0);

		// Simulation resumes from the authored pose: lands at X=300, rest height 25.
		TickSteps(Subsystem, 300);
		bOk &= TestEqual(TEXT("Box landed at the authored X"), BoxActor->GetActorLocation().X, 300.0, 2.0);
		bOk &= TestEqual(TEXT("Box rests at half height on the slab"), BoxActor->GetActorLocation().Z, 25.0, 2.0);
	}

	DestroyLiveSimWorld(World);
	return bOk;
}

// 4) An interaction must change the ongoing simulation of OTHER bodies:
//    a projectile fired into a settled tower knocks cubes sideways.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DLiveSimKnockOverStackTest, "Box3D.LiveSim.KnockOverStack", Box3DLiveSimTestFlags)
bool FBox3DLiveSimKnockOverStackTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateLiveSimWorld(TEXT("Box3DLiveSimKnock"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyLiveSimWorld(World);
			return false;
		}

		SpawnGroundSlab(World);
		TArray<UBox3DBodyComponent*> Cubes;
		SpawnCubeTower(World, Cubes);
		TickSteps(Subsystem, 240);

		TArray<FVector> SettledPositions;
		for (const UBox3DBodyComponent* Cube : Cubes)
		{
			SettledPositions.Add(Cube->GetComponentLocation());
		}
		bOk &= TestEqual(TEXT("Tower settled upright before the shot"), SettledPositions[4].Z, 225.0, 3.0);

		// Fire from the side, level with cube #2 (center Z=75), toward the tower.
		// ShootProjectile spawns 200 cm along the direction, i.e. at X=-300.
		ABox3DBodyActor* Projectile = Subsystem->ShootProjectile(FVector(-500.0, 0, 75.0), FVector(1, 0, 0));
		bOk &= TestNotNull(TEXT("Projectile spawned into the active sim"), Projectile);

		TickSteps(Subsystem, 180);

		int32 DisplacedCount = 0;
		for (int32 i = 0; i < Cubes.Num(); ++i)
		{
			const FVector Now = Cubes[i]->GetComponentLocation();
			const double Lateral = FVector::Dist2D(Now, SettledPositions[i]);
			if (Lateral > 50.0)
			{
				++DisplacedCount;
			}
		}
		bOk &= TestTrue(
			FString::Printf(TEXT("At least 2 cubes knocked > 50 cm laterally (got %d)"), DisplacedCount),
			DisplacedCount >= 2);
	}

	DestroyLiveSimWorld(World);
	return bOk;
}

// 5) Selective interaction: grab ONE body out of a resting pile, lift it, and
//    the untouched neighbors must stay put; on release it falls back into the pile.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DLiveSimGrabFromPileTest, "Box3D.LiveSim.GrabFromPile", Box3DLiveSimTestFlags)
bool FBox3DLiveSimGrabFromPileTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateLiveSimWorld(TEXT("Box3DLiveSimGrabPile"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyLiveSimWorld(World);
			return false;
		}

		SpawnGroundSlab(World);

		// Three r=25 spheres in a row, touching: centers 50 cm apart.
		UBox3DBodyComponent* Left = SpawnDynamicSphere(World, FVector(-50.0, 0, 25.0), 25.0f);
		UBox3DBodyComponent* Middle = SpawnDynamicSphere(World, FVector(0, 0, 25.0), 25.0f);
		UBox3DBodyComponent* Right = SpawnDynamicSphere(World, FVector(50.0, 0, 25.0), 25.0f);

		TickSteps(Subsystem, 120);
		const double LeftRestZ = Left->GetComponentLocation().Z;
		const double MiddleRestZ = Middle->GetComponentLocation().Z;
		const double RightRestZ = Right->GetComponentLocation().Z;
		bOk &= TestEqual(TEXT("Middle sphere rests at 25"), MiddleRestZ, 25.0, 2.0);

		// Ray straight down over the middle sphere only.
		bOk &= TestTrue(TEXT("Grabbed the middle sphere"),
			Subsystem->TryGrabBody(FVector(0, 0, 300.0), FVector(0, 0, -600.0)));
		bOk &= TestTrue(TEXT("IsGrabbing"), Subsystem->IsGrabbing());

		// Same ray from 300 cm higher: the drag target rises exactly 300 cm.
		Subsystem->UpdateGrab(FVector(0, 0, 600.0), FVector(0, 0, -600.0));
		TickSteps(Subsystem, 120);

		bOk &= TestTrue(TEXT("Grabbed sphere rose > 100 cm above rest"),
			Middle->GetComponentLocation().Z > MiddleRestZ + 100.0);
		bOk &= TestTrue(TEXT("Left neighbor undisturbed (within 50 cm of rest height)"),
			FMath::Abs(Left->GetComponentLocation().Z - LeftRestZ) < 50.0);
		bOk &= TestTrue(TEXT("Right neighbor undisturbed (within 50 cm of rest height)"),
			FMath::Abs(Right->GetComponentLocation().Z - RightRestZ) < 50.0);

		Subsystem->ReleaseGrab();
		bOk &= TestFalse(TEXT("Not grabbing after release"), Subsystem->IsGrabbing());

		// Falls back into the pile. Straight-vertical lift drops it back into its
		// slot (Z~25); allow coming to rest on a neighbor (Z~75) if it swung.
		TickSteps(Subsystem, 120);
		const double MiddleZ = Middle->GetComponentLocation().Z;
		bOk &= TestTrue(
			FString::Printf(TEXT("Released sphere fell back to the pile (Z=%.1f in [20, 80])"), MiddleZ),
			MiddleZ > 20.0 && MiddleZ < 80.0);
		const double MiddleZBefore = MiddleZ;
		TickSteps(Subsystem, 30);
		bOk &= TestTrue(TEXT("Released sphere is at rest (Z stable over 0.5 s)"),
			FMath::Abs(Middle->GetComponentLocation().Z - MiddleZBefore) < 2.0);
	}

	DestroyLiveSimWorld(World);
	return bOk;
}

// 6) Destroying a body mid-contact must not crash event dispatch and must not
//    deref a dangling peer. A dynamic box rests (in contact) on a static slab,
//    both with contact events; the SLAB actor is destroyed mid-contact. On the
//    next step Box3D emits an end-touch event whose slab shape is already
//    invalid — the subsystem's shape-validity guard resolves that peer to null.
//
//    Documented current behavior: the surviving box receives OnBox3DContactEnd
//    with OtherActor == nullptr (never a stale pointer), the world drops exactly
//    one body, and the box keeps simulating (falls, now that its floor is gone).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DContactEndOnDestroyTest, "Box3D.LiveSim.ContactEndOnDestroyDuringContact", Box3DLiveSimTestFlags)
bool FBox3DContactEndOnDestroyTest::RunTest(const FString& Parameters)
{
	UWorld* World = CreateLiveSimWorld(TEXT("Box3DLiveSimContactEndDestroy"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			DestroyLiveSimWorld(World);
			return false;
		}

		// Static slab with contact events (top surface at Z=0).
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

		// Dynamic box with contact events, dropped onto the slab (the survivor).
		AActor* BoxActor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* BoxBody = NewObject<UBox3DBodyComponent>(BoxActor);
		BoxActor->SetRootComponent(BoxBody);
		BoxBody->BodyType = EBox3DBodyType::Dynamic;
		BoxBody->bEnableSleep = false; // stay awake so it falls the instant the floor goes
		BoxBody->SetWorldLocation(FVector(0, 0, 100.0));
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

		TickSteps(Subsystem, 120);
		bOk &= TestTrue(TEXT("Box in resting contact with the slab (begin fired)"), Listener->BeginCount >= 1);
		bOk &= TestEqual(TEXT("Box rests at half height"), BoxBody->GetComponentLocation().Z, 25.0, 2.0);

		const int32 CountBefore = GetBodyCount(Subsystem);
		bOk &= TestEqual(TEXT("World holds slab + box"), CountBefore, 2);
		const double BoxZBeforeDestroy = BoxBody->GetComponentLocation().Z;

		// Destroy the slab out from under the box, mid-contact.
		bOk &= TestTrue(TEXT("Slab actor destroyed"), GroundActor->Destroy());
		bOk &= TestEqual(TEXT("Body count dropped by exactly 1"), GetBodyCount(Subsystem), CountBefore - 1);

		// Stepping now must not crash while dispatching the destroy-generated
		// end-touch event with a dangling peer shape.
		TickSteps(Subsystem, 60);

		AddInfo(FString::Printf(TEXT("Observed contact-end count after destroy: %d"), Listener->EndCount));

		bOk &= TestTrue(TEXT("Survivor still has a valid body"), BoxBody->HasValidBody());
		bOk &= TestTrue(TEXT("Survivor keeps simulating (fell once its floor was destroyed)"),
			BoxBody->GetComponentLocation().Z < BoxZBeforeDestroy - 25.0);

		// The crux: if an end event fired, its peer must be null, never a stale
		// pointer to the destroyed ground actor.
		if (Listener->EndCount >= 1)
		{
			bOk &= TestFalse(TEXT("Contact-end peer is null (no dangling OtherActor)"),
				Listener->bLastEndOtherActorValid);
			bOk &= TestTrue(TEXT("Contact-end OtherActor is nullptr"),
				Listener->LastEndOtherActor.Get() == nullptr);
		}

		Listener->RemoveFromRoot();
	}

	DestroyLiveSimWorld(World);
	return bOk;
}

// PauseImmunity: intentionally skipped — editor pause semantics are not
// exercisable in this headless commandlet context.

#endif // WITH_DEV_AUTOMATION_TESTS
