// Copyright 2026 kerinzeebart. All Rights Reserved.

// Task 1.1: shape hit-event opt-in flag plumbing + world threshold CVar.
// This test proves the flag reaches the native b3ShapeDef on the auto-shape
// path (UBox3DBodyComponent::bEnableHitEvents, no shape children), that the
// runtime SetHitEventsEnabled() setter walks the body's existing shapes, and
// that the box3d.HitEventThreshold CVar value lands on the b3World at
// creation. No dispatch of b3ContactHitEvents is implemented or tested here
// -- that arrives in a later task.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

static constexpr EAutomationTestFlags Box3DCombatTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	// Spawns a mesh-rooted actor with a UBox3DBodyComponent child so the body
	// takes the auto-shape path (no explicit shape children); mirrors the
	// mesh-root pattern in Box3DParityTest.cpp.
	UBox3DBodyComponent* SpawnAutoShapeBody(UWorld* World, bool bEnableHitEvents, const FVector& Location)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UStaticMeshComponent* MeshRoot = NewObject<UStaticMeshComponent>(Actor);
		MeshRoot->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Actor->SetRootComponent(MeshRoot);
		MeshRoot->SetWorldLocation(Location);
		MeshRoot->RegisterComponent();

		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
		Body->BodyType = EBox3DBodyType::Dynamic;
		Body->bEnableHitEvents = bEnableHitEvents;
		Body->AttachToComponent(MeshRoot, FAttachmentTransformRules::KeepRelativeTransform);
		Body->RegisterComponent();
		return Body;
	}

	// A body created via SpawnAutoShapeBody has exactly one auto-derived shape;
	// fetch it via b3Body_GetShapes (there is no per-shape id bookkeeping on the
	// UE side yet, so this goes straight to the native body).
	b3ShapeId GetSoleShapeId(b3BodyId BodyId)
	{
		b3ShapeId ShapeIds[1] = { b3_nullShapeId };
		const int32 Written = b3Body_GetShapes(BodyId, ShapeIds, 1);
		return Written > 0 ? ShapeIds[0] : b3_nullShapeId;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DHitEventsOptInTest, "Box3D.Combat.HitEventsOptIn", Box3DCombatTestFlags)
bool FBox3DHitEventsOptInTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DHitEventsOptInTest"));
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

		// Default body: bEnableHitEvents defaults to false, so its auto-derived
		// shape must NOT have hit events enabled.
		UBox3DBodyComponent* DefaultBody = SpawnAutoShapeBody(World, /*bEnableHitEvents=*/false, FVector(0, 0, 100.0));
		bOk &= TestTrue(TEXT("Default body has a valid Box3D body"), DefaultBody->HasValidBody());
		const b3ShapeId DefaultShapeId = GetSoleShapeId(DefaultBody->GetBodyId());
		bOk &= TestTrue(TEXT("Default body's auto shape exists"), b3Shape_IsValid(DefaultShapeId));
		bOk &= TestFalse(TEXT("Default body's shape has hit events OFF"), b3Shape_AreHitEventsEnabled(DefaultShapeId));

		// Opt-in body: bEnableHitEvents=true reaches the auto-shape's b3ShapeDef.
		UBox3DBodyComponent* OptInBody = SpawnAutoShapeBody(World, /*bEnableHitEvents=*/true, FVector(500.0, 0, 100.0));
		bOk &= TestTrue(TEXT("Opt-in body has a valid Box3D body"), OptInBody->HasValidBody());
		const b3ShapeId OptInShapeId = GetSoleShapeId(OptInBody->GetBodyId());
		bOk &= TestTrue(TEXT("Opt-in body's auto shape exists"), b3Shape_IsValid(OptInShapeId));
		bOk &= TestTrue(TEXT("Opt-in body's shape has hit events ON"), b3Shape_AreHitEventsEnabled(OptInShapeId));

		// Runtime setter: walks the body's existing shapes (guarded by
		// b3Shape_IsValid) and flips them live.
		OptInBody->SetHitEventsEnabled(false);
		bOk &= TestFalse(TEXT("SetHitEventsEnabled(false) disables the shape live"), b3Shape_AreHitEventsEnabled(OptInShapeId));
		OptInBody->SetHitEventsEnabled(true);
		bOk &= TestTrue(TEXT("SetHitEventsEnabled(true) re-enables the shape live"), b3Shape_AreHitEventsEnabled(OptInShapeId));

		// World threshold CVar: applied once at world creation via
		// b3World_SetHitEventThreshold, so the live native value must match
		// whatever the CVar held when the subsystem initialized.
		if (IConsoleVariable* ThresholdCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("box3d.HitEventThreshold")))
		{
			bOk &= TestEqual(TEXT("box3d.HitEventThreshold CVar value applied to the b3World"),
				b3World_GetHitEventThreshold(Subsystem->GetBox3DWorldId()), ThresholdCVar->GetFloat(), 1e-4f);
		}
		else
		{
			bOk &= TestTrue(TEXT("box3d.HitEventThreshold CVar is registered"), false);
		}
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
