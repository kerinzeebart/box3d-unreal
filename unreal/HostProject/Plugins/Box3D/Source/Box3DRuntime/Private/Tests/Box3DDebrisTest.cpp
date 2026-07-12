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

// Floating wreckage: with bFloatDebris enabled and a water plane at FloatWaterZ, a
// burst of chunks dropped just above the surface must SETTLE near the surface after
// a few sim seconds instead of free-falling past it. This also covers the ship
// wreckage config: LifeSeconds=45 with late fade (shrink only in the last 20% of
// life, so chunks must NOT have shrunk at 5 s), and the deterministic SinkEveryNth
// mix (every 4th chunk gets NO float force and descends, the rest settle). Default
// bFloatDebris=false is exercised by the other tests, which keep passing — proof the
// new path is opt-in.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DDebrisFloatsWhenEnabledTest, "Box3D.Combat.DebrisFloatsWhenEnabled", Box3DDebrisTestFlags)
bool FBox3DDebrisFloatsWhenEnabledTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeStartedWorld(TEXT("Box3DDebrisFloatsWhenEnabledTest"));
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

		// Ship wreckage config: float on a flat water plane, persist 45 s with the
		// shrink deferred to the last 20% of life, and sink every 4th chunk (indices
		// 3 and 7 of an 8-chunk pool). Live-read each step, so setting them after
		// RegisterComponent is fine.
		const float WaterZ = 500.0f;
		Pool->bFloatDebris = true;
		Pool->FloatWaterZ = WaterZ;
		Pool->LifeSeconds = 45.0f;       // fade starts at 0.8*45 = 36 s, long after this test
		Pool->FadeStartFraction = 0.8f;
		Pool->SinkEveryNth = 4;          // 2 of 8 chunks sink; 6 float

		// Burst all chunks just above the water with NO inherited velocity, so they
		// start essentially at rest and gravity + buoyancy do the rest.
		const FVector ImpactNormal(0, 0, 1);
		const FVector Inherited(0, 0, 0);
		const FVector ImpactPoint(0, 0, WaterZ + 100.0);
		const int32 Spawned = Pool->SpawnBurst(ImpactPoint, ImpactNormal, Inherited, PoolSize);
		bOk &= TestEqual(TEXT("Burst activated the whole pool"), Spawned, PoolSize);

		// Record a representative live chunk and its mesh scale, to prove the fade has
		// NOT started at 5 s (late-fade: shrink only in the last 20% of a 45 s life).
		ABox3DBodyActor* Sample = nullptr;
		FVector SampleScaleAtStart = FVector::OneVector;
		for (TActorIterator<ABox3DBodyActor> It(World); It; ++It)
		{
			if (It->GetActorLocation().Z > WaterZ - 50000.0) // a live (non-parked) chunk
			{
				Sample = *It;
				if (UStaticMeshComponent* M = Sample->GetMeshComponent())
				{
					SampleScaleAtStart = M->GetRelativeScale3D();
				}
				break;
			}
		}
		bOk &= TestNotNull(TEXT("Found a live sample chunk"), Sample);

		// Step 5 sim seconds (300 fixed steps at 1/60). Buoyancy is applied post-step.
		for (int32 Step = 0; Step < 300; ++Step)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		// Partition the live chunks: floaters settle near the water, sinkers descend
		// well below it (no buoyant force). With SinkEveryNth=4 over 8 chunks, exactly
		// 2 sink and 6 float — deterministic by index.
		int32 Checked = 0;
		int32 Floating = 0;
		int32 Sinking = 0;
		for (TActorIterator<ABox3DBodyActor> It(World); It; ++It)
		{
			const double Z = It->GetActorLocation().Z;
			if (Z < WaterZ - 50000.0)
			{
				continue; // a parked chunk (Z = -1e5); not part of this burst's live set
			}
			++Checked;
			if (Z > double(WaterZ) - 1000.0 && Z < double(WaterZ) + 300.0)
			{
				++Floating; // settled near the surface
			}
			else if (Z < double(WaterZ) - 2500.0)
			{
				++Sinking;   // free-fell far below (a sink index)
			}
		}

		bOk &= TestEqual(TEXT("Every burst chunk is still active/live (45 s life)"), Checked, PoolSize);
		bOk &= TestEqual(TEXT("Six chunks float near the water (float indices)"), Floating, 6);
		bOk &= TestEqual(TEXT("Two chunks sink (SinkEveryNth=4 indices 3,7)"), Sinking, 2);

		// Late fade: at 5 s (<< the 36 s fade start) the sample chunk has NOT shrunk.
		if (Sample)
		{
			if (UStaticMeshComponent* M = Sample->GetMeshComponent())
			{
				const FVector ScaleNow = M->GetRelativeScale3D();
				bOk &= TestTrue(
					FString::Printf(TEXT("No shrink while bobbing (scale %s ~ %s)"),
						*ScaleNow.ToString(), *SampleScaleAtStart.ToString()),
					ScaleNow.Equals(SampleScaleAtStart, 0.01));
			}
		}
	}
	TearDownWorld(World);
	return bOk;
}

// A moving, spatially varying provider replaces the flat fallback per chunk.
// After several seconds the floating chunks must converge on the provider's
// current surface, proving the pool pulls wave height on the deterministic clock.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DDebrisTracksWaveSurfaceTest, "Box3D.Combat.DebrisTracksWaveSurface", Box3DDebrisTestFlags)
bool FBox3DDebrisTracksWaveSurfaceTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeStartedWorld(TEXT("Box3DDebrisTracksWaveSurfaceTest"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			TearDownWorld(World);
			return false;
		}

		constexpr int32 PoolSize = 6;
		constexpr double BaseZ = 500.0;
		int32 ProviderCalls = 0;
		UBox3DDebrisPoolComponent* Pool = MakePool(World, PoolSize);
		Pool->bFloatDebris = true;
		Pool->FloatWaterZ = -5000.0f; // deliberately wrong: provider must win
		Pool->LifeSeconds = 20.0f;
		Pool->FloatSurfaceProvider = [&ProviderCalls](const FVector& P, float SimTime)
		{
			++ProviderCalls;
			return BaseZ + 45.0 * FMath::Sin(0.01 * P.X + 1.25 * double(SimTime));
		};

		Pool->SpawnBurst(FVector(0.0, 0.0, BaseZ + 100.0), FVector::UpVector, FVector::ZeroVector, PoolSize);
		for (int32 Step = 0; Step < 360; ++Step)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		const double SimTime = Subsystem->GetSimTimeSeconds();
		int32 NearSurface = 0;
		for (TActorIterator<ABox3DBodyActor> It(World); It; ++It)
		{
			const FVector P = It->GetActorLocation();
			if (P.Z < BaseZ - 10000.0)
			{
				continue;
			}
			const double SurfaceZ = BaseZ + 45.0 * FMath::Sin(0.01 * P.X + 1.25 * SimTime);
			if (FMath::Abs(P.Z - SurfaceZ) < 220.0)
			{
				++NearSurface;
			}
		}

		bOk &= TestTrue(TEXT("Wave surface provider was queried per fixed step"), ProviderCalls >= PoolSize * 300);
		bOk &= TestEqual(TEXT("Every floating chunk tracks the provider surface"), NearSurface, PoolSize);
	}
	TearDownWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
