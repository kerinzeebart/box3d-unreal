// Simulate-In-Editor authoring parity tests: auto-derived shapes from a static
// mesh, drive-actor-root semantics (body component as a child of a mesh root),
// and gizmo-style external-move write-back into the Box3D body.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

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

#endif // WITH_DEV_AUTOMATION_TESTS
