// Copyright 2026 kerinzeebart. All Rights Reserved.

// Buoyancy tests for UBox3DBuoyancyComponent in a real (transient, ticked)
// game world. World bootstrap copies Box3DRuntime/Private/Tests/
// Box3DComponentTest.cpp exactly (a game mode is required or actor BeginPlay is
// silently skipped, which would leave bodies uncreated and the OnPreStep hook
// unarmed). Tolerances are deliberately generous: these assert behaviour and
// signs, not exact settling values.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DGerstnerWave.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

static constexpr EAutomationTestFlags Box3DWaterTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace Box3DWaterTestUtil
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

	// Spawn a dynamic box body of the given half-extent (cm), density and world
	// location, with a buoyancy component. The caller may tweak the returned
	// component before ticking (waves, drag, grid...).
	static UBox3DBuoyancyComponent* SpawnBuoyantBox(
		UWorld* World, const FVector& HalfExtent, float Density, const FVector& Location,
		UBox3DBodyComponent*& OutBody)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Bod = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(Bod);
		Bod->BodyType = EBox3DBodyType::Dynamic;
		Bod->SetWorldLocation(Location);
		Bod->RegisterComponent();

		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
		Shape->HalfExtent = HalfExtent;
		Shape->Density = Density;
		Shape->AttachToComponent(Bod, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();

		UBox3DBuoyancyComponent* Buoy = NewObject<UBox3DBuoyancyComponent>(Actor);
		Buoy->WaterLevelZ = 0.0f;
		Buoy->RegisterComponent();

		OutBody = Bod;
		return Buoy;
	}

	// Spawn a plain (non-buoyant) dynamic box: deck cargo.
	static UBox3DBodyComponent* SpawnBox(
		UWorld* World, const FVector& HalfExtent, float Density, const FVector& Location)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Bod = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(Bod);
		Bod->BodyType = EBox3DBodyType::Dynamic;
		Bod->SetWorldLocation(Location);
		Bod->RegisterComponent();

		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
		Shape->HalfExtent = HalfExtent;
		Shape->Density = Density;
		Shape->AttachToComponent(Bod, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();
		return Bod;
	}
}

// A cube of relative density 0.5 settles roughly half-submerged: its centre
// hovers near the flat waterline (Z=0), never sinking away nor launching out.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DWaterFloatsTest, "Box3D.Water.FloatsAtDisplacementEquilibrium", Box3DWaterTestFlags)
bool FBox3DWaterFloatsTest::RunTest(const FString& Parameters)
{
	using namespace Box3DWaterTestUtil;
	UWorld* World = MakeWorld(TEXT("Box3DWaterFloat"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		UBox3DBodyComponent* Body = nullptr;
		UBox3DBuoyancyComponent* Buoy = SpawnBuoyantBox(
			World, FVector(50, 50, 50), /*Density*/ 500.0f, FVector(0, 0, 40), Body);
		Buoy->FluidDensity = 1000.0f;
		Buoy->LinearDragCoefficient = 5000.0f; // settle the bob quickly
		Buoy->AngularDragCoefficient = 3000.0f;

		double MinZ = TNumericLimits<double>::Max();
		double MaxZ = -TNumericLimits<double>::Max();
		for (int32 i = 0; i < 900; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
			const double Z = Body->GetComponentLocation().Z;
			MinZ = FMath::Min(MinZ, Z);
			MaxZ = FMath::Max(MaxZ, Z);
		}
		const double FinalZ = Body->GetComponentLocation().Z;

		bOk &= TestTrue(FString::Printf(TEXT("Settles near waterline (Z=%.1f, expect ~0)"), FinalZ),
			FMath::Abs(FinalZ) < 40.0);
		bOk &= TestTrue(FString::Printf(TEXT("Never sank away (minZ=%.1f > -100)"), MinZ), MinZ > -100.0);
		bOk &= TestTrue(FString::Printf(TEXT("Never launched (maxZ=%.1f < 200)"), MaxZ), MaxZ < 200.0);
	}
	DestroyWorld(World);
	return bOk;
}

// A cube of relative density 2.0 cannot be held up by full displacement
// (max buoyancy < weight): it descends well below the float depth and keeps
// going.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DWaterSinksTest, "Box3D.Water.DenseBodySinks", Box3DWaterTestFlags)
bool FBox3DWaterSinksTest::RunTest(const FString& Parameters)
{
	using namespace Box3DWaterTestUtil;
	UWorld* World = MakeWorld(TEXT("Box3DWaterSink"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		UBox3DBodyComponent* Body = nullptr;
		UBox3DBuoyancyComponent* Buoy = SpawnBuoyantBox(
			World, FVector(50, 50, 50), /*Density*/ 2000.0f, FVector(0, 0, 0), Body);
		Buoy->FluidDensity = 1000.0f;
		Buoy->LinearDragCoefficient = 500.0f;
		Buoy->AngularDragCoefficient = 500.0f;

		double MidZ = 0.0;
		for (int32 i = 0; i < 300; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
			if (i == 199) { MidZ = Body->GetComponentLocation().Z; }
		}
		const double FinalZ = Body->GetComponentLocation().Z;

		bOk &= TestTrue(FString::Printf(TEXT("Descended well below float depth (Z=%.1f < -200)"), FinalZ),
			FinalZ < -200.0);
		bOk &= TestTrue(FString::Printf(TEXT("Still sinking (final %.1f < mid %.1f)"), FinalZ, MidZ),
			FinalZ < MidZ - 10.0);
	}
	DestroyWorld(World);
	return bOk;
}

// MANDATORY FUNCTIONAL HANDEDNESS TEST. A wide flat raft floats; a dense cargo
// resting on its +Y half must roll the +Y edge DOWN in UE space. A mirrored
// implementation (Y-flip dropped from the force application point) lists the
// wrong way and fails this — a round-trip test could not catch it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DWaterListTest, "Box3D.Water.AsymmetricLoadListsCorrectDirection", Box3DWaterTestFlags)
bool FBox3DWaterListTest::RunTest(const FString& Parameters)
{
	using namespace Box3DWaterTestUtil;
	UWorld* World = MakeWorld(TEXT("Box3DWaterList"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		// Wide flat raft, relative density 0.3 -> floats high.
		UBox3DBodyComponent* Raft = nullptr;
		UBox3DBuoyancyComponent* Buoy = SpawnBuoyantBox(
			World, FVector(200, 200, 10), /*Density*/ 300.0f, FVector(0, 0, 0), Raft);
		Buoy->FluidDensity = 1000.0f;
		Buoy->AutoSampleGrid = FIntPoint(3, 3); // smoother righting torque
		Buoy->LinearDragCoefficient = 8000.0f;
		Buoy->AngularDragCoefficient = 8000.0f;

		// Dense cargo resting on the raft's +Y half.
		SpawnBox(World, FVector(30, 30, 30), /*Density*/ 2000.0f, FVector(0, 150, 45));

		for (int32 i = 0; i < 1200; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		// World Z of the raft's +Y and -Y edges (via its current transform).
		const FTransform RaftXf = Raft->GetComponentTransform();
		const double PlusYZ = RaftXf.TransformPosition(FVector(0, 200, 0)).Z;
		const double MinusYZ = RaftXf.TransformPosition(FVector(0, -200, 0)).Z;

		bOk &= TestTrue(
			FString::Printf(TEXT("+Y edge lists DOWN (+Y Z=%.1f < -Y Z=%.1f)"), PlusYZ, MinusYZ),
			PlusYZ < MinusYZ - 1.0);
	}
	DestroyWorld(World);
	return bOk;
}

// Determinism: two independent worlds, identical buoyant body under two Gerstner
// waves, stepped identically, land on the same transform to within 1e-6.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DWaterDeterminismTest, "Box3D.Water.DeterministicUnderWaves", Box3DWaterTestFlags)
bool FBox3DWaterDeterminismTest::RunTest(const FString& Parameters)
{
	using namespace Box3DWaterTestUtil;

	auto RunOnce = [](const TCHAR* Name, b3WorldTransform& OutXf)
	{
		UWorld* World = MakeWorld(Name);
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		UBox3DBodyComponent* Body = nullptr;
		UBox3DBuoyancyComponent* Buoy = SpawnBuoyantBox(
			World, FVector(50, 50, 50), 500.0f, FVector(120, -75, 60), Body);
		Buoy->FluidDensity = 1000.0f;
		Buoy->LinearDragCoefficient = 1500.0f;
		Buoy->AngularDragCoefficient = 1500.0f;
		{
			FBox3DGerstnerWave W1;
			W1.Amplitude = 30.0f; W1.Wavelength = 700.0f; W1.DirectionDegrees = 20.0f; W1.Steepness = 0.5f;
			FBox3DGerstnerWave W2;
			W2.Amplitude = 18.0f; W2.Wavelength = 400.0f; W2.DirectionDegrees = 115.0f; W2.Steepness = 0.7f;
			Buoy->Waves = { W1, W2 };
		}

		for (int32 i = 0; i < 120; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		OutXf = b3Body_GetTransform(Body->GetBodyId());
		DestroyWorld(World);
	};

	// Force a single worker so the comparison isolates the buoyancy pipeline's
	// determinism from any solver thread-scheduling variance (the CVar is read
	// at world creation, so set it before the runs).
	IConsoleVariable* WorkersCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("box3d.Workers"));
	const int32 OldWorkers = WorkersCVar ? WorkersCVar->GetInt() : 0;
	if (WorkersCVar) { WorkersCVar->Set(1); }

	b3WorldTransform A, B;
	RunOnce(TEXT("Box3DWaterDetA"), A);
	RunOnce(TEXT("Box3DWaterDetB"), B);

	if (WorkersCVar) { WorkersCVar->Set(OldWorkers); }

	bool bOk = true;
	bOk &= TestTrue(TEXT("pos.x matches"), FMath::Abs(A.p.x - B.p.x) < 1e-6);
	bOk &= TestTrue(TEXT("pos.y matches"), FMath::Abs(A.p.y - B.p.y) < 1e-6);
	bOk &= TestTrue(TEXT("pos.z matches"), FMath::Abs(A.p.z - B.p.z) < 1e-6);
	bOk &= TestTrue(TEXT("quat.x matches"), FMath::Abs(A.q.v.x - B.q.v.x) < 1e-6f);
	bOk &= TestTrue(TEXT("quat.y matches"), FMath::Abs(A.q.v.y - B.q.v.y) < 1e-6f);
	bOk &= TestTrue(TEXT("quat.z matches"), FMath::Abs(A.q.v.z - B.q.v.z) < 1e-6f);
	bOk &= TestTrue(TEXT("quat.w matches"), FMath::Abs(A.q.s - B.q.s) < 1e-6f);
	return bOk;
}

// Blueprint API: AddForceAtLocation off-centre produces BOTH linear and angular
// velocity with the correct signs. Force +X applied at a point offset +Z above
// the COM => linear +X and (r x F = +Z x +X = +Y) angular +Y.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DAddForceAtLocationTest, "Box3D.BlueprintApi.AddForceAtLocationTorques", Box3DWaterTestFlags)
bool FBox3DAddForceAtLocationTest::RunTest(const FString& Parameters)
{
	using namespace Box3DWaterTestUtil;
	UWorld* World = MakeWorld(TEXT("Box3DForceAtLoc"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		UBox3DBodyComponent* Body = SpawnBox(World, FVector(25, 25, 25), 1000.0f, FVector(0, 0, 0));
		Body->GravityScale = 0.0f; // isolate the applied force from gravity
		Body->bEnableSleep = false;
		bOk &= TestTrue(TEXT("Body valid"), Body->HasValidBody());

		for (int32 i = 0; i < 30; ++i)
		{
			// Off-centre point: 50 cm above the current COM, force along +X.
			const FVector Loc = Body->GetComponentLocation() + FVector(0, 0, 50);
			Body->AddForceAtLocation(FVector(120000.0, 0, 0), Loc, true);
			Subsystem->Tick(1.0f / 60.0f);
		}

		const FVector LinVel = Body->GetLinearVelocity();
		const FVector AngVel = Body->GetAngularVelocity();
		bOk &= TestTrue(FString::Printf(TEXT("Linear velocity +X (%.1f > 0)"), LinVel.X), LinVel.X > 10.0);
		bOk &= TestTrue(FString::Printf(TEXT("Angular velocity +Y (%.3f > 0)"), AngVel.Y), AngVel.Y > 0.01);
	}
	DestroyWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
