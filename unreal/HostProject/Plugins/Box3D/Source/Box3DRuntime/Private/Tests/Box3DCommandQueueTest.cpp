// Copyright 2026 kerinzeebart. All Rights Reserved.

// Contract tests for the world-owned remote/editor mutation boundary. Commands
// may be submitted from any thread, but execute deterministically on the game
// thread at the safe boundary before OnPreStep and b3World_Step.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/Async.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"

static constexpr EAutomationTestFlags Box3DCommandQueueTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	UWorld* MakeCommandQueueTestWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name);
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	void DestroyCommandQueueTestWorld(UWorld* World)
	{
		if (World->HasBegunPlay())
		{
			World->EndPlay(EEndPlayReason::EndPlayInEditor);
		}

		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCommandQueueFIFOTest,
	"Box3D.World.CommandQueue.MonotonicFIFOAtPreStep", Box3DCommandQueueTestFlags)
bool FBox3DCommandQueueFIFOTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCommandQueueTestWorld(TEXT("Box3DCommandFIFO"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	if (!TestNotNull(TEXT("Subsystem exists"), Subsystem))
	{
		DestroyCommandQueueTestWorld(World);
		return false;
	}

	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	TArray<int32> ExecutionOrder;
	TArray<uint64> Sequences;
	bool bAllCommandsRanBeforePreStep = false;
	for (int32 Value = 0; Value < 3; ++Value)
	{
		const FBox3DCommandSubmission Submission = Endpoint->Submit(
			[&ExecutionOrder, Value](UBox3DWorldSubsystem&) { ExecutionOrder.Add(Value); });
		TestTrue(TEXT("Current-generation command is accepted"), Submission.bAccepted);
		Sequences.Add(Submission.Sequence);
	}

	const FDelegateHandle PreStepHandle = Subsystem->OnPreStep.AddLambda(
		[&ExecutionOrder, &bAllCommandsRanBeforePreStep](UBox3DWorldSubsystem&, int64)
		{
			bAllCommandsRanBeforePreStep = ExecutionOrder == TArray<int32>({0, 1, 2});
		});
	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	Subsystem->OnPreStep.Remove(PreStepHandle);

	bool bOk = true;
	bOk &= TestTrue(TEXT("Commands execute in submission order"), ExecutionOrder == TArray<int32>({0, 1, 2}));
	bOk &= TestTrue(TEXT("Sequence numbers are strictly monotonic"),
		Sequences.Num() == 3 && Sequences[0] >= 1 && Sequences[0] < Sequences[1] && Sequences[1] < Sequences[2]);
	bOk &= TestTrue(TEXT("Queue drains before external pre-step listeners"), bAllCommandsRanBeforePreStep);
	DestroyCommandQueueTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCommandQueueOffThreadTest,
	"Box3D.World.CommandQueue.OffThreadRunsOnGameThread", Box3DCommandQueueTestFlags)
bool FBox3DCommandQueueOffThreadTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCommandQueueTestWorld(TEXT("Box3DCommandOffThread"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	if (!TestNotNull(TEXT("Subsystem exists"), Subsystem))
	{
		DestroyCommandQueueTestWorld(World);
		return false;
	}

	bool bExecuted = false;
	bool bExecutedOnGameThread = false;
	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	TFuture<FBox3DCommandSubmission> SubmissionFuture = Async(EAsyncExecution::ThreadPool,
		[Endpoint, &bExecuted, &bExecutedOnGameThread]()
		{
			return Endpoint->Submit(
				[&bExecuted, &bExecutedOnGameThread](UBox3DWorldSubsystem&)
				{
					bExecuted = true;
					bExecutedOnGameThread = IsInGameThread();
				});
		});
	const FBox3DCommandSubmission Submission = SubmissionFuture.Get();

	bool bOk = TestTrue(TEXT("Off-thread submission is accepted"), Submission.bAccepted);
	bOk &= TestFalse(TEXT("Submission alone does not execute the command"), bExecuted);
	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	bOk &= TestTrue(TEXT("Command executes at the next fixed-step boundary"), bExecuted);
	bOk &= TestTrue(TEXT("Command executes only on the game thread"), bExecutedOnGameThread);
	DestroyCommandQueueTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCommandQueueDuringStepTest,
	"Box3D.World.CommandQueue.DuringStepDefersToNextStep", Box3DCommandQueueTestFlags)
bool FBox3DCommandQueueDuringStepTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCommandQueueTestWorld(TEXT("Box3DCommandDuringStep"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	if (!TestNotNull(TEXT("Subsystem exists"), Subsystem))
	{
		DestroyCommandQueueTestWorld(World);
		return false;
	}

	bool bExecuted = false;
	Subsystem->ArmDuringStepSubmissionForTesting(
		[&bExecuted](UBox3DWorldSubsystem&) { bExecuted = true; });

	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	const FBox3DCommandSubmission Submission = Subsystem->GetDuringStepSubmissionForTesting();
	bool bOk = TestTrue(TEXT("Submission while bIsStepping is true is accepted"), Submission.bAccepted);
	bOk &= TestFalse(TEXT("Command submitted during the native step does not run in the same step"), bExecuted);
	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	bOk &= TestTrue(TEXT("Deferred command runs at the following pre-step boundary"), bExecuted);
	DestroyCommandQueueTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCommandQueueReentrantTest,
	"Box3D.World.CommandQueue.ReentrantSubmissionDefers", Box3DCommandQueueTestFlags)
bool FBox3DCommandQueueReentrantTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCommandQueueTestWorld(TEXT("Box3DCommandReentrant"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	int32 ExecuteCount = 0;
	Endpoint->Submit([Endpoint, &ExecuteCount](UBox3DWorldSubsystem&)
		{
			++ExecuteCount;
			Endpoint->Submit([&ExecuteCount](UBox3DWorldSubsystem&) { ++ExecuteCount; });
		});
	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	bool bOk = TestEqual(TEXT("Reentrant command is absent from the active snapshot"), ExecuteCount, 1);
	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	bOk &= TestEqual(TEXT("Reentrant command executes at the next boundary"), ExecuteCount, 2);
	DestroyCommandQueueTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCommandQueueTeardownTest,
	"Box3D.World.CommandQueue.TeardownCancelsExactlyOnce", Box3DCommandQueueTestFlags)
bool FBox3DCommandQueueTeardownTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCommandQueueTestWorld(TEXT("Box3DCommandTeardown"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	if (!TestNotNull(TEXT("Subsystem exists"), Subsystem))
	{
		DestroyCommandQueueTestWorld(World);
		return false;
	}

	int32 ExecuteCount = 0;
	int32 CompletionCount = 0;
	bool bCompletionOnGameThread = false;
	EBox3DCommandCompletion Completion = EBox3DCommandCompletion::Executed;
	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	const FBox3DCommandSubmission Submission = Endpoint->Submit(
		[&ExecuteCount](UBox3DWorldSubsystem&) { ++ExecuteCount; },
		[&CompletionCount, &Completion, &bCompletionOnGameThread](EBox3DCommandCompletion InCompletion)
		{
			++CompletionCount;
			Completion = InCompletion;
			bCompletionOnGameThread = IsInGameThread();
		});
	TestTrue(TEXT("Command queued before teardown is accepted"), Submission.bAccepted);

	DestroyCommandQueueTestWorld(World);
	bool bOk = TestEqual(TEXT("Cancelled command never executes"), ExecuteCount, 0);
	bOk &= TestEqual(TEXT("Cancellation completes exactly once"), CompletionCount, 1);
	bOk &= TestEqual(TEXT("Teardown reports cancellation"), Completion, EBox3DCommandCompletion::Cancelled);
	bOk &= TestTrue(TEXT("Cancellation completion runs on the game thread"), bCompletionOnGameThread);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCommandQueueRejectedAfterTeardownTest,
	"Box3D.World.CommandQueue.EndpointRejectsAfterTeardown", Box3DCommandQueueTestFlags)
bool FBox3DCommandQueueRejectedAfterTeardownTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCommandQueueTestWorld(TEXT("Box3DCommandEndpointClosed"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	if (!TestNotNull(TEXT("Subsystem exists"), Subsystem))
	{
		DestroyCommandQueueTestWorld(World);
		return false;
	}

	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	DestroyCommandQueueTestWorld(World);

	std::atomic<int32> CallbackCount { 0 };
	const FBox3DCommandSubmission Submission = Async(EAsyncExecution::ThreadPool, [Endpoint, &CallbackCount]()
		{
			return Endpoint->Submit(
				[](UBox3DWorldSubsystem&) {},
				[&CallbackCount](EBox3DCommandCompletion) { ++CallbackCount; });
		}).Get();

	bool bOk = TestFalse(TEXT("Closed endpoint rejects without touching its former subsystem"), Submission.bAccepted);
	bOk &= TestEqual(TEXT("Rejected submission has no sequence"), Submission.Sequence, uint64(0));
	bOk &= TestEqual(TEXT("Rejected submission has no asynchronous callback"), CallbackCount.load(), 0);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCommandQueueExecutedCompletionTest,
	"Box3D.World.CommandQueue.ExecutedCompletesExactlyOnce", Box3DCommandQueueTestFlags)
bool FBox3DCommandQueueExecutedCompletionTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCommandQueueTestWorld(TEXT("Box3DCommandExecutedCompletion"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	int32 CompletionCount = 0;
	bool bOnGameThread = false;
	EBox3DCommandCompletion Result = EBox3DCommandCompletion::Cancelled;
	Endpoint->Submit([](UBox3DWorldSubsystem&) {},
		[&](EBox3DCommandCompletion InResult)
		{
			++CompletionCount;
			bOnGameThread = IsInGameThread();
			Result = InResult;
		});
	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	bool bOk = TestEqual(TEXT("Executed command completes exactly once"), CompletionCount, 1);
	bOk &= TestEqual(TEXT("Completion reports execution"), Result, EBox3DCommandCompletion::Executed);
	bOk &= TestTrue(TEXT("Execution completion runs on game thread"), bOnGameThread);
	DestroyCommandQueueTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCommandQueueConcurrentProducersTest,
	"Box3D.World.CommandQueue.ConcurrentProducersFollowSequence", Box3DCommandQueueTestFlags)
bool FBox3DCommandQueueConcurrentProducersTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCommandQueueTestWorld(TEXT("Box3DCommandConcurrent"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	struct FToken { uint64 Sequence = 0; };
	TArray<TSharedPtr<FToken, ESPMode::ThreadSafe>> Tokens;
	TArray<TFuture<FBox3DCommandSubmission>> Futures;
	TArray<uint64> ExecutionSequences;
	for (int32 Index = 0; Index < 32; ++Index)
	{
		TSharedPtr<FToken, ESPMode::ThreadSafe> Token = MakeShared<FToken, ESPMode::ThreadSafe>();
		Tokens.Add(Token);
		Futures.Add(Async(EAsyncExecution::ThreadPool, [Endpoint, Token, &ExecutionSequences]()
			{
				return Endpoint->Submit([Token, &ExecutionSequences](UBox3DWorldSubsystem&)
					{ ExecutionSequences.Add(Token->Sequence); });
			}));
	}
	for (int32 Index = 0; Index < Futures.Num(); ++Index)
	{
		const FBox3DCommandSubmission Submission = Futures[Index].Get();
		Tokens[Index]->Sequence = Submission.Sequence;
		TestTrue(TEXT("Concurrent submission accepted"), Submission.bAccepted);
	}
	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	TArray<uint64> Sorted = ExecutionSequences;
	Sorted.Sort();
	bool bOk = TestEqual(TEXT("Every concurrent producer executes"), ExecutionSequences.Num(), 32);
	bOk &= TestTrue(TEXT("Execution order follows assigned sequence"), ExecutionSequences == Sorted);
	DestroyCommandQueueTestWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCommandQueueTeardownRaceTest,
	"Box3D.World.CommandQueue.EndpointSubmissionRacesTeardown", Box3DCommandQueueTestFlags)
bool FBox3DCommandQueueTeardownRaceTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCommandQueueTestWorld(TEXT("Box3DCommandTeardownRace"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	FEvent* Start = FPlatformProcess::GetSynchEventFromPool(true);
	std::atomic<int32> CompletionCount { 0 };
	TArray<TFuture<FBox3DCommandSubmission>> Futures;
	for (int32 Index = 0; Index < 32; ++Index)
	{
		Futures.Add(Async(EAsyncExecution::ThreadPool, [Endpoint, Start, &CompletionCount]()
			{
				Start->Wait();
				return Endpoint->Submit([](UBox3DWorldSubsystem&) {},
					[&CompletionCount](EBox3DCommandCompletion) { ++CompletionCount; });
			}));
	}
	Start->Trigger();
	DestroyCommandQueueTestWorld(World);
	int32 AcceptedCount = 0;
	for (TFuture<FBox3DCommandSubmission>& Future : Futures)
	{
		AcceptedCount += Future.Get().bAccepted ? 1 : 0;
	}
	FPlatformProcess::ReturnSynchEventToPool(Start);
	bool bOk = TestEqual(TEXT("Every accepted racing command is cancelled exactly once"), CompletionCount.load(), AcceptedCount);
	const FBox3DCommandSubmission ClosedSubmission = Endpoint->Submit([](UBox3DWorldSubsystem&) {});
	bOk &= TestFalse(TEXT("Endpoint remains closed after the race"), ClosedSubmission.bAccepted);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCommandQueueCommandTeardownTest,
	"Box3D.World.CommandQueue.CommandTeardownCancelsSnapshot", Box3DCommandQueueTestFlags)
bool FBox3DCommandQueueCommandTeardownTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCommandQueueTestWorld(TEXT("Box3DCommandSelfTeardown"));
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	int32 SecondExecuteCount = 0;
	EBox3DCommandCompletion SecondCompletion = EBox3DCommandCompletion::Executed;
	Endpoint->Submit([](UBox3DWorldSubsystem& InSubsystem) { InSubsystem.Deinitialize(); });
	Endpoint->Submit([&](UBox3DWorldSubsystem&) { ++SecondExecuteCount; },
		[&](EBox3DCommandCompletion Result) { SecondCompletion = Result; });
	Subsystem->Tick(Subsystem->GetFixedTimeStep());
	bool bOk = TestEqual(TEXT("Command-triggered teardown prevents native step completion"), Subsystem->GetStepCount(), int64(0));
	bOk &= TestEqual(TEXT("Remaining snapshot command does not execute"), SecondExecuteCount, 0);
	bOk &= TestEqual(TEXT("Remaining snapshot command is cancelled"), SecondCompletion, EBox3DCommandCompletion::Cancelled);
	DestroyCommandQueueTestWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
