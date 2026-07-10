// Copyright 2026 kerinzeebart. All Rights Reserved.

// Each demo actor must build its scene on BeginPlay (correct body count) and
// actually simulate (bodies move). Small scene parameters keep this fast.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBoxStackDemo.h"
#include "Box3DDominoesDemo.h"
#include "Box3DFallingBoxesDemo.h"
#include "Box3DInstancedBodiesComponent.h"
#include "Box3DLargePyramidDemo.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags Box3DDemoTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DDemoActorsTest, "Box3D.Demos.AllDemosBuildAndSimulate", Box3DDemoTestFlags)
bool FBox3DDemoActorsTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DDemosTest"));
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

		const FTransform Origin = FTransform::Identity;

		// Small parameter sets; expected counts derive from the build loops.
		ABox3DLargePyramidDemo* Pyramid = World->SpawnActorDeferred<ABox3DLargePyramidDemo>(
			ABox3DLargePyramidDemo::StaticClass(), FTransform(FVector(0, 0, 0)));
		Pyramid->BaseCount = 10; // 10*11/2 = 55 boxes
		Pyramid->FinishSpawning(FTransform(FVector(0, 0, 0)));

		ABox3DFallingBoxesDemo* Falling = World->SpawnActorDeferred<ABox3DFallingBoxesDemo>(
			ABox3DFallingBoxesDemo::StaticClass(), FTransform(FVector(100000, 0, 0)));
		Falling->LayerCount = 2; // 2*8*8 = 128 boxes
		Falling->FinishSpawning(FTransform(FVector(100000, 0, 0)));

		ABox3DBoxStackDemo* Stack = World->SpawnActorDeferred<ABox3DBoxStackDemo>(
			ABox3DBoxStackDemo::StaticClass(), FTransform(FVector(0, 100000, 0)));
		Stack->BoxCount = 10;
		Stack->FinishSpawning(FTransform(FVector(0, 100000, 0)));

		ABox3DDominoesDemo* Dominoes = World->SpawnActorDeferred<ABox3DDominoesDemo>(
			ABox3DDominoesDemo::StaticClass(), FTransform(FVector(-100000, 0, 0)));
		Dominoes->RingCount = 1; // 181 dominoes (alpha 0..360 step 2)
		Dominoes->FinishSpawning(FTransform(FVector(-100000, 0, 0)));

		bOk &= TestEqual(TEXT("Pyramid body count"), Pyramid->GetBodies()->GetBox3DBodyCount(), 55);
		bOk &= TestEqual(TEXT("FallingBoxes body count"), Falling->GetBodies()->GetBox3DBodyCount(), 128);
		bOk &= TestEqual(TEXT("BoxStack body count"), Stack->GetBodies()->GetBox3DBodyCount(), 10);
		bOk &= TestEqual(TEXT("Dominoes body count"), Dominoes->GetBodies()->GetBox3DBodyCount(), 181);

		// Falling boxes start airborne: their instances must descend.
		FTransform Before;
		Falling->GetBodies()->GetInstanceTransform(0, Before, /*bWorldSpace*/ true);
		for (int32 i = 0; i < 120; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		FTransform After;
		Falling->GetBodies()->GetInstanceTransform(0, After, /*bWorldSpace*/ true);
		bOk &= TestTrue(TEXT("Falling box descended"), After.GetLocation().Z < Before.GetLocation().Z - 50.0);

		// The pushed first domino must have moved/tipped.
		FTransform Domino0;
		Dominoes->GetBodies()->GetInstanceTransform(0, Domino0, true);
		const FVector Domino0Start = FVector(-100000, 0, 0) + FVector(700.0, 0, 80.0); // ring radius 7 m
		bOk &= TestTrue(TEXT("First domino was pushed"),
			!Domino0.GetLocation().Equals(Domino0Start, 1.0));
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DEditorPreviewTest, "Box3D.Demos.EditorPreviewShowsScene", Box3DDemoTestFlags)
bool FBox3DEditorPreviewTest::RunTest(const FString& Parameters)
{
	// In a non-game (editor) world the demo must show its scene as visual-only
	// instances via OnConstruction -- no Box3D bodies (no subsystem exists), but
	// the tower is visible before Simulate is pressed. UE-physics authoring parity.
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false, TEXT("Box3DPreviewTest"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Editor);
	WorldContext.SetCurrentWorld(World);

	bool bOk = true;
	{
		ABox3DBoxStackDemo* Stack = World->SpawnActor<ABox3DBoxStackDemo>();
		bOk &= TestNotNull(TEXT("Spawned in editor world"), Stack);
		if (Stack)
		{
			bOk &= TestEqual(TEXT("Preview instance count"), Stack->GetBodies()->GetInstanceCount(), Stack->BoxCount);
			bOk &= TestEqual(TEXT("No physics bodies in preview"), Stack->GetBodies()->GetBox3DBodyCount(), 0);
			bOk &= TestNull(TEXT("No subsystem in editor world"), World->GetSubsystem<UBox3DWorldSubsystem>());
		}
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
