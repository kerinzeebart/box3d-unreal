// Revolute (hinge) joint: a dynamic body pinned to a static anchor by a hinge
// stays at the pivot radius instead of free-falling. Exercises the two-body
// wiring, lazy creation, and frame conversion in UBox3DJointComponent.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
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

#endif // WITH_DEV_AUTOMATION_TESTS
