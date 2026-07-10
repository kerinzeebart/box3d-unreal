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
#include "GerstnerWaterWaves.h"
#include "HAL/IConsoleManager.h"
#include "WaterBodyComponent.h"
#include "WaterBodyCustomActor.h"
#include "WaterWaves.h"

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

	// Query depth passed to the water body; MUST match Box3DWaterBodyQueryDepthCm
	// in Box3DBuoyancyComponent.cpp so the reference surface equals what the
	// component samples.
	static constexpr float WaterBodyQueryDepthCm = 1.0e5f;

	// Spawn a WaterBodyCustom with two deterministic Gerstner waves and a base
	// plane at BaseZ (cm). Returns the actor; OutComp is its water body component
	// (guaranteed HasWaves()). Custom (Transition) bodies support waves and spawn
	// without needing a WaterZone, reproducing the reported "ship hovers over
	// WaterBodyCustom" scenario directly.
	static AWaterBodyCustom* SpawnWavyWaterBody(UWorld* World, double BaseZ, UWaterBodyComponent*& OutComp)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AWaterBodyCustom* WaterBody = World->SpawnActor<AWaterBodyCustom>(
			FVector(0, 0, BaseZ), FRotator::ZeroRotator, Params);
		if (!WaterBody)
		{
			OutComp = nullptr;
			return nullptr;
		}

		UGerstnerWaterWaves* Waves = NewObject<UGerstnerWaterWaves>(WaterBody);
		UGerstnerWaterWaveGeneratorSimple* Gen = NewObject<UGerstnerWaterWaveGeneratorSimple>(Waves);
		Gen->NumWaves = 2;
		Gen->Seed = 1234;
		Gen->Randomness = 0.0f;
		Gen->MinWavelength = 1500.0f;
		Gen->MaxWavelength = 3000.0f;
		Gen->MinAmplitude = 20.0f;
		Gen->MaxAmplitude = 25.0f;
		Gen->WindAngleDeg = 0.0f;
		Gen->DirectionAngularSpreadDeg = 30.0f;
		Gen->SmallWaveSteepness = 0.1f;
		Gen->LargeWaveSteepness = 0.1f;
		Waves->GerstnerWaveGenerator = Gen;
		Waves->RecomputeWaves(/*bAllowBPScript=*/false);
		WaterBody->SetWaterWaves(Waves);

		OutComp = WaterBody->GetWaterBodyComponent();
		return WaterBody;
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

// WaterBody mode with no water body in the world must warn once and then behave
// exactly like flat AnalyticWaves: a relative-density-0.5 cube settles at the
// flat WaterLevelZ. Proves the graceful fallback path.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DWaterBodyFallbackTest, "Box3D.Water.WaterBodyModeFallsBackWhenUnbound", Box3DWaterTestFlags)
bool FBox3DWaterBodyFallbackTest::RunTest(const FString& Parameters)
{
	using namespace Box3DWaterTestUtil;
	UWorld* World = MakeWorld(TEXT("Box3DWaterFallback"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		UBox3DBodyComponent* Body = nullptr;
		UBox3DBuoyancyComponent* Buoy = SpawnBuoyantBox(
			World, FVector(50, 50, 50), /*Density*/ 500.0f, FVector(0, 0, 40), Body);
		Buoy->FluidDensity = 1000.0f;
		Buoy->LinearDragCoefficient = 5000.0f;
		Buoy->AngularDragCoefficient = 3000.0f;
		Buoy->WaterLevelZ = 25.0f; // non-zero: fallback must rest here, not at 0.
		Buoy->SurfaceMode = EBox3DWaterSurfaceMode::WaterBody; // but no water body exists.

		// The fallback path logs a one-time warning; expect it so the automation
		// framework does not flag the warning as an unexpected message.
		AddExpectedError(TEXT("falling back to AnalyticWaves"),
			EAutomationExpectedErrorFlags::Contains, 0);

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

		// GetWaterSurfaceZ must report flat WaterLevelZ everywhere (no water body).
		const double Surf = Buoy->GetWaterSurfaceZ(FVector(300, -200, 0), 3.0f);
		bOk &= TestTrue(FString::Printf(TEXT("Surface flat at WaterLevelZ (%.2f == 25)"), Surf),
			FMath::Abs(Surf - 25.0) < 1e-3);
		bOk &= TestTrue(FString::Printf(TEXT("Settles at WaterLevelZ (Z=%.1f, expect ~25)"), FinalZ),
			FMath::Abs(FinalZ - 25.0) < 40.0);
		bOk &= TestTrue(FString::Printf(TEXT("Never sank away (minZ=%.1f > -100)"), MinZ), MinZ > -100.0);
		bOk &= TestTrue(FString::Printf(TEXT("Never launched (maxZ=%.1f < 250)"), MaxZ), MaxZ < 250.0);
	}
	DestroyWorld(World);
	return bOk;
}

// WaterBody mode must sample the water body's OWN rendered Gerstner surface (the
// fix for "ship hovers over WaterBodyCustom"). Two checks:
//  (1) Exactness: the component's GetWaterSurfaceZ equals the water body's own
//      base-Z + GetWaveHeightAtPosition at the same XY / sim time, to numeric
//      tolerance — proving physics samples exactly what the engine draws.
//  (2) End-to-end: a floating box's settled Z tracks that surface as it rises
//      and falls across several wave phases, positively correlated (i.e. it
//      floats ON the waves, not hovering flat).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DWaterBodyMatchesTest, "Box3D.Water.WaterBodyModeMatchesRenderedSurface", Box3DWaterTestFlags)
bool FBox3DWaterBodyMatchesTest::RunTest(const FString& Parameters)
{
	using namespace Box3DWaterTestUtil;
	UWorld* World = MakeWorld(TEXT("Box3DWaterMatch"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		const double BaseZ = 0.0;
		UWaterBodyComponent* WaterComp = nullptr;
		AWaterBodyCustom* WaterBody = SpawnWavyWaterBody(World, BaseZ, WaterComp);
		if (!TestNotNull(TEXT("WaterBodyCustom spawned"), WaterBody) ||
			!TestNotNull(TEXT("WaterBodyComponent"), WaterComp))
		{
			DestroyWorld(World); return false;
		}
		if (!TestTrue(TEXT("Water body HasWaves()"), WaterComp->HasWaves()))
		{
			DestroyWorld(World); return false;
		}

		UBox3DBodyComponent* Body = nullptr;
		UBox3DBuoyancyComponent* Buoy = SpawnBuoyantBox(
			World, FVector(50, 50, 50), /*Density*/ 500.0f, FVector(0, 0, 60), Body);
		Buoy->FluidDensity = 1000.0f;
		Buoy->LinearDragCoefficient = 4000.0f;
		Buoy->AngularDragCoefficient = 4000.0f;
		Buoy->WaterLevelZ = -9999.0f; // poison: must be ignored in WaterBody mode.
		Buoy->SurfaceMode = EBox3DWaterSurfaceMode::WaterBody;
		Buoy->WaterBodyActor = WaterBody;

		// Bind (first valid-body pre-step) and let the float settle onto the surface.
		for (int32 i = 0; i < 600; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		// (1) Exactness of the sampler vs the water body's own surface function.
		auto Reference = [&](const FVector& P, float T) -> double
		{
			FVector N = FVector::UpVector;
			// Same public wave-evaluation path the component uses.
			return BaseZ + WaterComp->GetWaterWaves()->GetWaveHeightAtPosition(
				FVector(P.X, P.Y, BaseZ), WaterBodyQueryDepthCm, T, N);
		};
		const FVector Probes[] = { FVector(0, 0, 0), FVector(350, -220, 0), FVector(-500, 400, 0) };
		const float ProbeTimes[] = { 0.0f, 1.3f, 2.7f };
		double MaxExactErr = 0.0;
		for (const FVector& P : Probes)
		{
			for (float T : ProbeTimes)
			{
				const double Got = Buoy->GetWaterSurfaceZ(P, T);
				const double Ref = Reference(P, T);
				MaxExactErr = FMath::Max(MaxExactErr, FMath::Abs(Got - Ref));
			}
		}
		bOk &= TestTrue(FString::Printf(TEXT("Sampler exactly matches water body surface (max err %.4f cm)"), MaxExactErr),
			MaxExactErr < 1e-2);

		// The poisoned WaterLevelZ must not leak into the surface height.
		bOk &= TestTrue(TEXT("WaterLevelZ ignored in WaterBody mode"),
			FMath::Abs(Buoy->GetWaterSurfaceZ(FVector(0, 0, 0), 0.0f) - (-9999.0)) > 1000.0);

		// (2) End-to-end tracking across several phases.
		double SumBody = 0, SumSurf = 0, SumBB = 0, SumSS = 0, SumBS = 0;
		double SurfMin = TNumericLimits<double>::Max(), SurfMax = -SurfMin;
		double BodyMin = TNumericLimits<double>::Max(), BodyMax = -BodyMin;
		double MaxTrackErr = 0.0;
		int32 N = 0;
		for (int32 i = 0; i < 240; ++i) // ~4 s, spanning multiple wave periods
		{
			Subsystem->Tick(1.0f / 60.0f);
			if (i % 8 != 0) { continue; }
			const float T = float(Subsystem->GetSimTimeSeconds());
			const FVector BodyLoc = Body->GetComponentLocation();
			const double SurfZ = Reference(BodyLoc, T);
			MaxTrackErr = FMath::Max(MaxTrackErr, FMath::Abs(BodyLoc.Z - SurfZ));
			SumBody += BodyLoc.Z; SumSurf += SurfZ;
			SumBB += BodyLoc.Z * BodyLoc.Z; SumSS += SurfZ * SurfZ; SumBS += BodyLoc.Z * SurfZ;
			SurfMin = FMath::Min(SurfMin, SurfZ); SurfMax = FMath::Max(SurfMax, SurfZ);
			BodyMin = FMath::Min(BodyMin, BodyLoc.Z); BodyMax = FMath::Max(BodyMax, BodyLoc.Z);
			++N;
		}
		const double CovBS = SumBS - SumBody * SumSurf / N;
		const double VarB = SumBB - SumBody * SumBody / N;
		const double VarS = SumSS - SumSurf * SumSurf / N;
		const double Corr = (VarB > KINDA_SMALL_NUMBER && VarS > KINDA_SMALL_NUMBER)
			? CovBS / FMath::Sqrt(VarB * VarS) : 0.0;

		bOk &= TestTrue(FString::Printf(TEXT("Water surface actually moves (range %.1f cm > 15)"), SurfMax - SurfMin),
			(SurfMax - SurfMin) > 15.0);
		bOk &= TestTrue(FString::Printf(TEXT("Body rides the waves, not hovering flat (range %.1f cm > 8)"), BodyMax - BodyMin),
			(BodyMax - BodyMin) > 8.0);
		bOk &= TestTrue(FString::Printf(TEXT("Body Z tracks surface (max err %.1f cm < 45)"), MaxTrackErr),
			MaxTrackErr < 45.0);
		bOk &= TestTrue(FString::Printf(TEXT("Body Z positively correlated with surface (r=%.2f > 0.5)"), Corr),
			Corr > 0.5);
	}
	DestroyWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
