// Copyright 2026 kerinzeebart. All Rights Reserved.

// World-isolation tests: each UWorld owns an independent UBox3DWorldSubsystem
// backed by a separate b3 world (Box3D allows up to 128). Stepping one world's
// subsystem must not advance another's, and tearing a world down must leave the
// others simulating cleanly.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyComponent.h"
#include "Box3DSphereShapeComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

static constexpr EAutomationTestFlags Box3DWorldTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	struct FBox3DTestProducerTickFunction final : FTickFunction
	{
		explicit FBox3DTestProducerTickFunction(int32& InRunCount)
			: RunCount(InRunCount)
		{
			TickGroup = TG_PrePhysics;
			EndTickGroup = TG_PrePhysics;
			bCanEverTick = true;
			bStartWithTickEnabled = true;
		}

		virtual void ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent) override
		{
			++RunCount;
		}

		virtual FString DiagnosticMessage() override
		{
			return TEXT("Box3D test producer");
		}

		virtual FName DiagnosticContext(bool bDetailed) override
		{
			return TEXT("Box3DTest");
		}

		int32& RunCount;
	};

	UWorld* MakeIsolatedWorld(EWorldType::Type WorldType, const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(WorldType, false, Name);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(WorldType);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	UWorld* MakeIsolatedGameWorld(const TCHAR* Name)
	{
		return MakeIsolatedWorld(EWorldType::Game, Name);
	}

	void DestroyIsolatedWorld(UWorld* World)
	{
		if (World->HasBegunPlay())
		{
			World->EndPlay(EEndPlayReason::EndPlayInEditor);
		}

		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}

	// A lone dynamic sphere in free fall (no ground): its Z is a direct probe of
	// whether its world was stepped.
	UBox3DBodyComponent* SpawnFreeFaller(UWorld* World, const FVector& Location)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Body = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(Body);
		Body->BodyType = EBox3DBodyType::Dynamic;
		Body->SetWorldLocation(Location);
		Body->RegisterComponent();
		UBox3DSphereShapeComponent* Shape = NewObject<UBox3DSphereShapeComponent>(Actor);
		Shape->Radius = 25.0f;
		Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();
		return Body;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DPrePhysicsTickTest, "Box3D.World.PrePhysicsTickAndPrerequisite", Box3DWorldTestFlags)
bool FBox3DPrePhysicsTickTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeIsolatedGameWorld(TEXT("Box3DPrePhysicsTick"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem exists"), Subsystem))
		{
			DestroyIsolatedWorld(World);
			return false;
		}

		FTickFunction& SolverTick = Subsystem->GetPrePhysicsTickFunction();
		bOk &= TestTrue(TEXT("Dedicated solver tick is registered"), SolverTick.IsTickFunctionRegistered());
		bOk &= TestEqual(TEXT("Solver tick is configured for PrePhysics"), int32(SolverTick.TickGroup), int32(TG_PrePhysics));
		bOk &= TestEqual(TEXT("Solver tick cannot be deferred beyond PrePhysics"), int32(SolverTick.EndTickGroup), int32(TG_PrePhysics));

		int32 ProducerRuns = 0;
		bool bProducerRanBeforePreStep = false;
		FBox3DTestProducerTickFunction ProducerTick(ProducerRuns);
		ProducerTick.RegisterTickFunction(World->PersistentLevel);
		ProducerTick.SetTickFunctionEnable(true);
		SolverTick.AddPrerequisite(World, ProducerTick);
		const FDelegateHandle PreStepHandle = Subsystem->OnPreStep.AddLambda(
			[&ProducerRuns, &bProducerRanBeforePreStep](UBox3DWorldSubsystem&, int64)
			{
				bProducerRanBeforePreStep = ProducerRuns == 1;
			});

		const int64 StepsBeforeWorldTick = Subsystem->GetStepCount();
		World->Tick(LEVELTICK_All, Subsystem->GetFixedTimeStep());

		Subsystem->OnPreStep.Remove(PreStepHandle);
		SolverTick.RemovePrerequisite(World, ProducerTick);
		ProducerTick.UnRegisterTickFunction();

		bOk &= TestEqual(TEXT("Engine world tick invokes the solver exactly once"), Subsystem->GetStepCount(), StepsBeforeWorldTick + 1);
		bOk &= TestEqual(TEXT("Registered producer runs exactly once"), ProducerRuns, 1);
		bOk &= TestTrue(TEXT("Solver pre-step runs after its explicit producer prerequisite"), bProducerRanBeforePreStep);
	}

	DestroyIsolatedWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DPIERecreateLifecycleTest, "Box3D.World.PIERecreateLifecycle", Box3DWorldTestFlags)
bool FBox3DPIERecreateLifecycleTest::RunTest(const FString& Parameters)
{
	const int32 WorldCountBaseline = b3GetWorldCount();
	bool bOk = true;
	auto RunPIECycle = [this, &bOk, WorldCountBaseline](const TCHAR* Name)
	{
		UWorld* World = MakeIsolatedWorld(EWorldType::PIE, Name);
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(FString::Printf(TEXT("%s subsystem exists"), Name), Subsystem))
		{
			DestroyIsolatedWorld(World);
			return;
		}

		const b3WorldId WorldId = Subsystem->GetBox3DWorldId();
		bOk &= TestTrue(FString::Printf(TEXT("%s creates a native Box3D world"), Name), b3World_IsValid(WorldId));
		bOk &= TestEqual(FString::Printf(TEXT("%s advances the native world count"), Name), b3GetWorldCount(), WorldCountBaseline + 1);

		const int64 StepsBeforeTick = Subsystem->GetStepCount();
		World->Tick(LEVELTICK_All, Subsystem->GetFixedTimeStep());
		bOk &= TestEqual(FString::Printf(TEXT("%s engine tick advances exactly one Box3D step"), Name), Subsystem->GetStepCount(), StepsBeforeTick + 1);

		DestroyIsolatedWorld(World);
		bOk &= TestFalse(FString::Printf(TEXT("%s teardown invalidates its native world"), Name), b3World_IsValid(WorldId));
		bOk &= TestEqual(FString::Printf(TEXT("%s teardown returns native count to baseline"), Name), b3GetWorldCount(), WorldCountBaseline);
	};

	RunPIECycle(TEXT("Box3DPIEFirst"));
	RunPIECycle(TEXT("Box3DPIESecond"));
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DMultiWorldIsolationTest, "Box3D.World.MultiWorldIsolation", Box3DWorldTestFlags)
bool FBox3DMultiWorldIsolationTest::RunTest(const FString& Parameters)
{
	const int32 WorldCountBaseline = b3GetWorldCount();
	UWorld* WorldA = MakeIsolatedGameWorld(TEXT("Box3DWorldA"));
	UWorld* WorldB = MakeIsolatedGameWorld(TEXT("Box3DWorldB"));

	bool bOk = true;
	{
		UBox3DWorldSubsystem* SubA = WorldA->GetSubsystem<UBox3DWorldSubsystem>();
		UBox3DWorldSubsystem* SubB = WorldB->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem A"), SubA) || !TestNotNull(TEXT("Subsystem B"), SubB))
		{
			DestroyIsolatedWorld(WorldB);
			DestroyIsolatedWorld(WorldA);
			return false;
		}
		bOk &= TestEqual(TEXT("Two game worlds add exactly two Box3D worlds"),
			b3GetWorldCount(), WorldCountBaseline + 2);

		// Distinct b3 worlds underpin the two subsystems (b3WorldId is
		// {index1, generation}; B3_ID_EQUALS is for body/shape ids only).
		const b3WorldId WidA = SubA->GetBox3DWorldId();
		const b3WorldId WidB = SubB->GetBox3DWorldId();
		bOk &= TestTrue(TEXT("The two worlds have distinct b3 world ids"),
			WidA.index1 != WidB.index1 || WidA.generation != WidB.generation);

		const FVector StartPos(0, 0, 500.0);
		UBox3DBodyComponent* BallA = SpawnFreeFaller(WorldA, StartPos);
		UBox3DBodyComponent* BallB = SpawnFreeFaller(WorldB, StartPos);
		bOk &= TestTrue(TEXT("Both balls valid"), BallA->HasValidBody() && BallB->HasValidBody());
		bOk &= TestEqual(TEXT("World A owns its free-faller before teardown"),
			b3World_GetCounters(WidA).bodyCount, 1);
		bOk &= TestEqual(TEXT("World B owns its free-faller before teardown"),
			b3World_GetCounters(WidB).bodyCount, 1);

		// Step ONLY world A for 1 s.
		for (int32 i = 0; i < 60; ++i)
		{
			SubA->Tick(1.0f / 60.0f);
		}

		bOk &= TestTrue(TEXT("Ball A fell (its world was stepped)"),
			BallA->GetComponentLocation().Z < StartPos.Z - 100.0);
		bOk &= TestEqual(TEXT("Ball B did not move (its world was never stepped)"),
			BallB->GetComponentLocation().Z, StartPos.Z, 0.5);

		// Tear down world A; world B must be unaffected and still steppable.
		const double BallBZBeforeDestroy = BallB->GetComponentLocation().Z;
		DestroyIsolatedWorld(WorldA);
		WorldA = nullptr;
		bOk &= TestFalse(TEXT("Destroying A invalidates its native world and all of its bodies"),
			b3World_IsValid(WidA));
		bOk &= TestEqual(TEXT("Destroying A returns the native world count to B's baseline"),
			b3GetWorldCount(), WorldCountBaseline + 1);

		bOk &= TestNotNull(TEXT("Subsystem B still alive after A destroyed"),
			WorldB->GetSubsystem<UBox3DWorldSubsystem>());

		for (int32 i = 0; i < 60; ++i)
		{
			SubB->Tick(1.0f / 60.0f);
		}
		bOk &= TestTrue(TEXT("Ball B now falls (world B keeps simulating after A is gone)"),
			BallB->GetComponentLocation().Z < BallBZBeforeDestroy - 100.0);
	}

	if (WorldA)
	{
		DestroyIsolatedWorld(WorldA);
	}
	DestroyIsolatedWorld(WorldB);
	bOk &= TestEqual(TEXT("Destroying all test worlds returns the native world count to baseline"),
		b3GetWorldCount(), WorldCountBaseline);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
