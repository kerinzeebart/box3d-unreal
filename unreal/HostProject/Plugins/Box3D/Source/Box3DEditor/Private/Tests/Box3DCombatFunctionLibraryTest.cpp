// Copyright 2026 kerinzeebart. All Rights Reserved.

// Task 5.3: the combat editor function library (UBox3DEditorFunctionLibrary) end to
// end in a real (transient, ticked) game world. World bootstrap follows
// Box3DFloodingTest.cpp exactly (a game mode / begun-play world is required or actor
// BeginPlay is silently skipped, leaving the body uncreated and the flooding/debris
// hooks unarmed). We spawn a test hull over flat water, let it settle, breach it
// amidships, tick, and assert the combat pipeline responded: a compartment took on
// water and debris is flying.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DEditorFunctionLibrary.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags Box3DCombatLibTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace Box3DCombatLibTestUtil
{
	static UWorld* MakeWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	static void DestroyWorld(UWorld* World)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}
}

// Spawn a test hull over flat water (WaterLevelZ=0, hull at ~Z=0), settle it, breach
// it amidships (Tier 2), tick, and read stats. A compartment must have taken on water
// and debris must be flying. Stats are read within the debris chunks' active window
// (default ActiveSeconds=6 + FadeSeconds=3; we read ~3 s after the breach).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCombatFunctionLibraryTest, "Box3D.Editor.CombatFunctionLibrary", Box3DCombatLibTestFlags)
bool FBox3DCombatFunctionLibraryTest::RunTest(const FString& Parameters)
{
	using namespace Box3DCombatLibTestUtil;
	bool bOk = true;

	UWorld* World = MakeWorld(TEXT("Box3DCombatLib"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

	// Spawn the breachable test hull at the surface.
	AActor* Ship = UBox3DEditorFunctionLibrary::SpawnCombatTestShip(World, FVector(0, 0, 0));
	if (!TestNotNull(TEXT("SpawnCombatTestShip returns an actor"), Ship))
	{
		DestroyWorld(World);
		return false;
	}

	// Settle / arm the flooding + debris hooks (first valid-body pre-step arms them).
	for (int32 i = 0; i < 60; ++i)
	{
		Subsystem->Tick(1.0f / 60.0f);
	}

	// Breach her amidships, Tier 2 (500 cm^2 hole, 8 debris chunks).
	bOk &= TestTrue(TEXT("BreachTestShipAmidships(Tier 2) succeeds"),
		UBox3DEditorFunctionLibrary::BreachTestShipAmidships(Ship, 2));

	// Let water flood in and the debris fly (3 s, well inside the chunks' active life).
	for (int32 i = 0; i < 180; ++i)
	{
		Subsystem->Tick(1.0f / 60.0f);
	}

	FBox3DCombatStats Stats;
	bOk &= TestTrue(TEXT("GetCombatStats finds the test hull"),
		UBox3DEditorFunctionLibrary::GetCombatStats(World, Stats));

	float MaxFill = 0.0f;
	for (float Fill : Stats.CompartmentFills)
	{
		MaxFill = FMath::Max(MaxFill, Fill);
	}
	bOk &= TestTrue(
		FString::Printf(TEXT("At least one compartment took on water (max fill %.4f > 0, %d compartments)"),
			MaxFill, Stats.CompartmentFills.Num()),
		MaxFill > 0.0f);
	bOk &= TestTrue(
		FString::Printf(TEXT("Debris is flying after the breach (active %d > 0, pool %d)"),
			Stats.DebrisActive, Stats.DebrisPoolSize),
		Stats.DebrisActive > 0);

	DestroyWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
