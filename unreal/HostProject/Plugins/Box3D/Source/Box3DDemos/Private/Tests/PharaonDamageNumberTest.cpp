// Copyright 2026 kerinzeebart. All Rights Reserved.

// Cosmetic combat-damage-number placement test. APharaonDamageNumber is a
// world-space floating number spawned at a hull hit; since the impact explosion
// (NS_Explosion) now bursts at the same point, the number spawns lifted by
// SpawnHeightOffsetCm so it reads over the blast. This asserts that lift
// deterministically (no rendering / no player camera needed). Named Box3D.Pharaon.*
// so the "Automation RunTests Box3D" gate picks it up.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PharaonDamageNumber.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags PharaonDamageNumberTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	UWorld* MakeDamageNumberWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(Name));
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	void TearDownDamageNumberWorld(UWorld* World)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonDamageNumberSpawnsAboveImpact,
	"Box3D.Pharaon.DamageNumberSpawnsAboveImpact", PharaonDamageNumberTestFlags)

bool FPharaonDamageNumberSpawnsAboveImpact::RunTest(const FString& /*Parameters*/)
{
	UWorld* World = MakeDamageNumberWorld(TEXT("PharaonDamageNumber"));

	const FVector Impact(1000.0, -500.0, 300.0);
	APharaonDamageNumber* Number =
		APharaonDamageNumber::SpawnAtImpact(World, Impact, /*Tier*/ 3, /*DamageInt*/ 250);

	TestNotNull(TEXT("damage number spawned"), Number);
	if (Number)
	{
		const float Offset = Number->SpawnHeightOffsetCm;
		TestTrue(TEXT("spawn offset lifts the number above the blast"), Offset > 0.0f);

		const FVector Loc = Number->GetActorLocation();
		TestTrue(TEXT("X held at impact"), FMath::IsNearlyEqual(Loc.X, Impact.X, 1.0));
		TestTrue(TEXT("Y held at impact"), FMath::IsNearlyEqual(Loc.Y, Impact.Y, 1.0));
		TestTrue(TEXT("Z lifted above impact by SpawnHeightOffsetCm"),
			FMath::IsNearlyEqual(Loc.Z, Impact.Z + double(Offset), 1.0));
	}

	TearDownDamageNumberWorld(World);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
