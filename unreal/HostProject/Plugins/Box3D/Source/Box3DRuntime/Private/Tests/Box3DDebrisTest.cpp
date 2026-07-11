// Copyright 2026 kerinzeebart. All Rights Reserved.

// Task 2.1: UBox3DDebrisPoolComponent -- pooled deterministic debris bursts.
// DebrisPoolRecycles proves the pool never allocates mid-play: three bursts of
// PoolSize chunks keep the live actor count == PoolSize and GetActiveCount()
// bounded by PoolSize (the second and third bursts recycle the oldest active
// chunks). DebrisInheritsVelocity is the cone functional-direction check: a
// burst fired along +X with +X inherited velocity must give every chunk a
// velocity with positive X.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DDebrisPoolComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags Box3DDebrisTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	UWorld* MakeStartedWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	void TearDownWorld(UWorld* World)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}

	// Spawns a plain actor carrying a debris pool component with the requested
	// pool size; registering it runs BeginPlay (the world has begun play), which
	// pre-spawns the parked chunk actors.
	UBox3DDebrisPoolComponent* MakePool(UWorld* World, int32 PoolSize)
	{
		AActor* Owner = World->SpawnActor<AActor>();
		UBox3DDebrisPoolComponent* Pool = NewObject<UBox3DDebrisPoolComponent>(Owner);
		Pool->PoolSize = PoolSize;
		Owner->AddInstanceComponent(Pool);
		Pool->RegisterComponent();
		return Pool;
	}

	int32 CountBodyActors(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<ABox3DBodyActor> It(World); It; ++It)
		{
			++Count;
		}
		return Count;
	}
}

// Three bursts of PoolSize chunks must never grow the pool: the live chunk
// actor count stays == PoolSize and GetActiveCount() never exceeds PoolSize.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DDebrisPoolRecyclesTest, "Box3D.Combat.DebrisPoolRecycles", Box3DDebrisTestFlags)
bool FBox3DDebrisPoolRecyclesTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeStartedWorld(TEXT("Box3DDebrisPoolRecyclesTest"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			TearDownWorld(World);
			return false;
		}

		const int32 PoolSize = 8;
		UBox3DDebrisPoolComponent* Pool = MakePool(World, PoolSize);

		bOk &= TestEqual(TEXT("Pool pre-spawned PoolSize chunk actors"), Pool->GetPoolActorCount(), PoolSize);
		bOk &= TestEqual(TEXT("PoolSize chunk actors exist in the world"), CountBodyActors(World), PoolSize);
		bOk &= TestEqual(TEXT("No chunks active before any burst"), Pool->GetActiveCount(), 0);

		const FVector ImpactNormal(1, 0, 0);
		const FVector Inherited(800, 0, 0);

		for (int32 Burst = 0; Burst < 3; ++Burst)
		{
			const int32 Spawned = Pool->SpawnBurst(FVector(0, 0, 500), ImpactNormal, Inherited, PoolSize);
			bOk &= TestEqual(FString::Printf(TEXT("Burst %d activates PoolSize chunks"), Burst), Spawned, PoolSize);
			bOk &= TestTrue(FString::Printf(TEXT("Burst %d: GetActiveCount() <= PoolSize"), Burst), Pool->GetActiveCount() <= PoolSize);
			bOk &= TestEqual(FString::Printf(TEXT("Burst %d: live chunk actors still == PoolSize"), Burst), CountBodyActors(World), PoolSize);

			// Advance a little so the next burst recycles chunks with an older
			// spawn serial (and a different deterministic seed).
			for (int32 Step = 0; Step < 5; ++Step)
			{
				Subsystem->Tick(1.0f / 60.0f);
			}
		}

		bOk &= TestEqual(TEXT("After three bursts the pool has not allocated new actors"), CountBodyActors(World), PoolSize);
		bOk &= TestTrue(TEXT("Active count still bounded by PoolSize"), Pool->GetActiveCount() <= PoolSize);
	}
	TearDownWorld(World);
	return bOk;
}

// Cone functional-direction check: a burst fired along +X with +X inherited
// velocity gives every activated chunk a velocity with positive X.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DDebrisInheritsVelocityTest, "Box3D.Combat.DebrisInheritsVelocity", Box3DDebrisTestFlags)
bool FBox3DDebrisInheritsVelocityTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeStartedWorld(TEXT("Box3DDebrisInheritsVelocityTest"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			TearDownWorld(World);
			return false;
		}

		const int32 PoolSize = 16;
		UBox3DDebrisPoolComponent* Pool = MakePool(World, PoolSize);

		const FVector ImpactNormal(1, 0, 0);
		const FVector Inherited(800, 0, 0);
		const int32 Spawned = Pool->SpawnBurst(FVector(0, 0, 500), ImpactNormal, Inherited, PoolSize);
		bOk &= TestEqual(TEXT("Burst activated the whole pool"), Spawned, PoolSize);
		bOk &= TestEqual(TEXT("All chunks active"), Pool->GetActiveCount(), PoolSize);

		// Read velocities before any step so nothing has integrated gravity yet.
		int32 Checked = 0;
		int32 PositiveX = 0;
		float MinSpeed = TNumericLimits<float>::Max();
		for (TActorIterator<ABox3DBodyActor> It(World); It; ++It)
		{
			UBox3DBodyComponent* Body = It->GetBodyComponent();
			if (!Body || !Body->HasValidBody())
			{
				continue;
			}
			const FVector Vel = Body->GetLinearVelocity();
			++Checked;
			if (Vel.X > 0.0)
			{
				++PositiveX;
			}
			MinSpeed = FMath::Min(MinSpeed, (float)Vel.Size());
		}

		bOk &= TestEqual(TEXT("Checked every activated chunk"), Checked, PoolSize);
		bOk &= TestEqual(TEXT("Every chunk velocity has positive X (cone around +X normal)"), PositiveX, PoolSize);
		bOk &= TestTrue(TEXT("Every chunk inherited a non-zero launch speed"), MinSpeed > 1.0f);
	}
	TearDownWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
