// Copyright 2026 kerinzeebart. All Rights Reserved.

// Compartment-flooding tests for UBox3DFloodingComponent in a real (transient,
// ticked) game world. World bootstrap follows Box3DWaterTest.cpp exactly (a game
// mode is required or actor BeginPlay is silently skipped, leaving bodies
// uncreated and the OnPreStep hooks unarmed). Tolerances assert behaviour and
// SIGNS, not exact settling values.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DFloodingComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

static constexpr EAutomationTestFlags Box3DFloodTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace Box3DFloodTestUtil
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

	// A box hull with a buoyancy component AND a flooding component. HalfExtent in
	// cm; the caller may tweak the returned components (waves, grid, drag, breaches)
	// before ticking.
	static UBox3DFloodingComponent* SpawnFloodingShip(
		UWorld* World, const FVector& HalfExtent, float Density, const FVector& Location,
		EBox3DBodyType BodyType, UBox3DBodyComponent*& OutBody, UBox3DBuoyancyComponent*& OutBuoy)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* Bod = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(Bod);
		Bod->BodyType = BodyType;
		Bod->SetWorldLocation(Location);
		Bod->RegisterComponent();

		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
		Shape->HalfExtent = HalfExtent;
		Shape->Density = Density;
		Shape->AttachToComponent(Bod, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();

		UBox3DBuoyancyComponent* Buoy = NewObject<UBox3DBuoyancyComponent>(Actor);
		Buoy->WaterLevelZ = 0.0f;
		Buoy->FluidDensity = 1000.0f;
		Buoy->RegisterComponent();

		UBox3DFloodingComponent* Flood = NewObject<UBox3DFloodingComponent>(Actor);
		Flood->RegisterComponent();

		OutBody = Bod;
		OutBuoy = Buoy;
		return Flood;
	}
}

// A breach one metre below the flat waterline floods monotonically; the SAME
// breach raised so its hole sits above the surface ingests nothing. Bodies are
// kinematic so the hole depth is fixed and the ingestion gate (head > 0) is
// isolated from any bobbing/sinking.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DBreachFloodsTest, "Box3D.Water.BreachBelowWaterlineFloods", Box3DFloodTestFlags)
bool FBox3DBreachFloodsTest::RunTest(const FString& Parameters)
{
	using namespace Box3DFloodTestUtil;
	bool bOk = true;

	// (a) Hole 1 m below the surface: water level at +100 cm, hull frozen at Z=0,
	// hole at body-local (0,0,0) => world Z 0 => head = 100 cm = 1 m.
	{
		UWorld* World = MakeWorld(TEXT("Box3DFloodBelow"));
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		UBox3DBodyComponent* Body = nullptr;
		UBox3DBuoyancyComponent* Buoy = nullptr;
		UBox3DFloodingComponent* Flood = SpawnFloodingShip(
			World, FVector(200, 100, 60), /*Density*/ 500.0f, FVector(0, 0, 0),
			EBox3DBodyType::Kinematic, Body, Buoy);
		Buoy->WaterLevelZ = 100.0f; // surface 1 m above the frozen hull centre
		Flood->PumpRateLitersPerS = 0.0f;

		// Arm (first valid-body pre-step) before adding the breach so it maps to a
		// compartment immediately; a small hole keeps fill well under capacity.
		Subsystem->Tick(1.0f / 60.0f);
		Flood->AddBreach(FVector(0, 0, 0), /*HoleAreaCm2*/ 50.0f);

		double L30 = 0, L60 = 0, L90 = 0;
		for (int32 i = 0; i < 90; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
			if (i == 29) { L30 = Flood->GetTotalFloodedLiters(); }
			if (i == 59) { L60 = Flood->GetTotalFloodedLiters(); }
			if (i == 89) { L90 = Flood->GetTotalFloodedLiters(); }
		}
		bOk &= TestTrue(FString::Printf(TEXT("Fills monotonically below waterline (%.2f < %.2f < %.2f L)"), L30, L60, L90),
			L30 > 0.0 && L60 > L30 && L90 > L60);
		DestroyWorld(World);
	}

	// (b) Same breach, hull raised to Z=150 so the hole (world Z 150) is above the
	// surface (100): head < 0, no ingestion.
	{
		UWorld* World = MakeWorld(TEXT("Box3DFloodAbove"));
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		UBox3DBodyComponent* Body = nullptr;
		UBox3DBuoyancyComponent* Buoy = nullptr;
		UBox3DFloodingComponent* Flood = SpawnFloodingShip(
			World, FVector(200, 100, 60), /*Density*/ 500.0f, FVector(0, 0, 150),
			EBox3DBodyType::Kinematic, Body, Buoy);
		Buoy->WaterLevelZ = 100.0f;
		Flood->PumpRateLitersPerS = 0.0f;

		Subsystem->Tick(1.0f / 60.0f);
		Flood->AddBreach(FVector(0, 0, 0), /*HoleAreaCm2*/ 50.0f);

		for (int32 i = 0; i < 90; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		bOk &= TestTrue(FString::Printf(TEXT("Hole above surface ingests nothing (%.4f L == 0)"), Flood->GetTotalFloodedLiters()),
			Flood->GetTotalFloodedLiters() <= KINDA_SMALL_NUMBER);
		DestroyWorld(World);
	}

	return bOk;
}

// MANDATORY FUNCTIONAL HANDEDNESS TEST. Breaching only the STARBOARD (+Y local)
// compartments must roll the +Y rail DOWN in UE space.
//
// Handedness derivation (from Box3DMath.h):
//   * The flood-water weight is applied at the compartment centroid, a +Y-local
//     world point, straight down (along gravity). Box3DMath::ToB3Pos maps a UE
//     point (X,Y,Z) -> b3 (X,-Y,Z): the Y axis is MIRRORED. So a +Y-UE centroid
//     lands on the correct (mirrored) b3 side, and the downward force there
//     produces a torque that lowers the +Y rail and raises the -Y rail.
//   * SampleVolumeScale independently removes buoyancy on the flooded +Y side,
//     which also drops +Y. Both effects agree.
//   * A MIRRORED implementation (Y-flip dropped from the force point) would apply
//     the weight on the -Y b3 side and list to PORT — this test would fail and
//     nothing else (round-trip conversions still pass) would catch it.
// This matches the convention already asserted by
// Box3D.Water.AsymmetricLoadListsCorrectDirection (a +Y load lists +Y down).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DListTest, "Box3D.Water.ListsTowardFloodedSide", Box3DFloodTestFlags)
bool FBox3DListTest::RunTest(const FString& Parameters)
{
	using namespace Box3DFloodTestUtil;
	UWorld* World = MakeWorld(TEXT("Box3DFloodList"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		UBox3DBodyComponent* Ship = nullptr;
		UBox3DBuoyancyComponent* Buoy = nullptr;
		UBox3DFloodingComponent* Flood = SpawnFloodingShip(
			World, FVector(200, 100, 40), /*Density*/ 400.0f, FVector(0, 0, 0),
			EBox3DBodyType::Dynamic, Ship, Buoy);
		Buoy->AutoSampleGrid = FIntPoint(6, 4); // resolve the +Y/-Y buoyancy asymmetry
		Buoy->LinearDragCoefficient = 8000.0f;
		Buoy->AngularDragCoefficient = 8000.0f;
		Flood->PumpRateLitersPerS = 0.0f;

		// Let the hull settle level, then breach a single STARBOARD (+Y) compartment.
		Subsystem->Tick(1.0f / 60.0f);
		Flood->AddBreach(FVector(0, 50, -35), /*HoleAreaCm2*/ 120.0f); // +Y, near the bottom

		for (int32 i = 0; i < 1500; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		const FTransform ShipXf = Ship->GetComponentTransform();
		const double PlusYZ = ShipXf.TransformPosition(FVector(0, 100, 0)).Z;  // starboard rail
		const double MinusYZ = ShipXf.TransformPosition(FVector(0, -100, 0)).Z; // port rail

		bOk &= TestTrue(
			FString::Printf(TEXT("Starboard (+Y) rail lists DOWN (+Y Z=%.1f < -Y Z=%.1f)"), PlusYZ, MinusYZ),
			PlusYZ < MinusYZ - 1.0);
	}
	DestroyWorld(World);
	return bOk;
}

// A small hole with a pump rate above its ingress: the fill trends to zero.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DPumpTest, "Box3D.Water.PumpBeatsSmallHole", Box3DFloodTestFlags)
bool FBox3DPumpTest::RunTest(const FString& Parameters)
{
	using namespace Box3DFloodTestUtil;
	UWorld* World = MakeWorld(TEXT("Box3DFloodPump"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		UBox3DBodyComponent* Body = nullptr;
		UBox3DBuoyancyComponent* Buoy = nullptr;
		UBox3DFloodingComponent* Flood = SpawnFloodingShip(
			World, FVector(200, 100, 60), /*Density*/ 500.0f, FVector(0, 0, 0),
			EBox3DBodyType::Kinematic, Body, Buoy);
		Buoy->WaterLevelZ = 100.0f; // 1 m head over the frozen hull
		// Pump OFF for the fill phase: the component default (20 L/s) beats this
		// tiny hole's ~1.3 L/s ingress within every step, so the peak would read 0.
		Flood->PumpRateLitersPerS = 0.0f;

		Subsystem->Tick(1.0f / 60.0f);
		// A tiny hole: Torricelli Q at 1 m head ~ 0.6 * 5e-4 m^2 * 4.43 ~ 1.3 L/s,
		// far below the 20 L/s pump.
		const int32 Id = Flood->AddBreach(FVector(0, 0, 0), /*HoleAreaCm2*/ 5.0f);

		// Let a little water in first (pump only drains compartments that hold water).
		for (int32 i = 0; i < 60; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		const double Peak = Flood->GetTotalFloodedLiters();
		// Plug is not needed: with the pump above the ingress the fill must fall.
		Flood->PumpRateLitersPerS = 20.0f;
		for (int32 i = 0; i < 600; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		const double Settled = Flood->GetTotalFloodedLiters();

		bOk &= TestTrue(FString::Printf(TEXT("Some water entered first (peak %.2f L > 0)"), Peak), Peak > 0.0);
		bOk &= TestTrue(FString::Printf(TEXT("Pump beats the hole; fill trends to 0 (%.3f L < %.3f)"), Settled, Peak),
			Settled < Peak && Settled < 0.5);
	}
	DestroyWorld(World);
	return bOk;
}

// Two large breaches with no pump: the hull floods, loses buoyancy and gains
// weight faster than it can float, and sinks well below its starting depth
// within the time-to-sink budget (180 sim seconds). Breaches are sized up so the
// sink completes quickly in wall-clock while remaining a true emergent sink
// (net weight > available buoyancy), not a weakened "Z dropped a bit" assertion.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DSinksTest, "Box3D.Water.ShipSinksWhenBreached", Box3DFloodTestFlags)
bool FBox3DSinksTest::RunTest(const FString& Parameters)
{
	using namespace Box3DFloodTestUtil;
	UWorld* World = MakeWorld(TEXT("Box3DFloodSink"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { DestroyWorld(World); return false; }

		const FVector Half(200, 100, 50); // hull height = 100 cm
		UBox3DBodyComponent* Ship = nullptr;
		UBox3DBuoyancyComponent* Buoy = nullptr;
		UBox3DFloodingComponent* Flood = SpawnFloodingShip(
			World, Half, /*Density*/ 500.0f, FVector(0, 0, 0),
			EBox3DBodyType::Dynamic, Ship, Buoy);
		// One buoyancy sample per flooding compartment (3x2 over 3x2). The default
		// 2x2 grid puts all four samples at the hull CORNERS — compartments 2/3
		// (mid-length, where the breaches go) would contain NO sample, so their
		// fill could never remove any displaced volume and the hull would settle at
		// the no-scale equilibrium instead of foundering. SampleVolumeScale scales
		// the compartment CONTAINING each sample (by design, brief F3.1); the
		// coupling therefore needs sample-in-compartment coverage, exactly like
		// ListsTowardFloodedSide's explicit 6x4 grid.
		Buoy->AutoSampleGrid = FIntPoint(3, 2);
		Buoy->LinearDragCoefficient = 4000.0f;
		Buoy->AngularDragCoefficient = 4000.0f;
		Flood->PumpRateLitersPerS = 0.0f;

		const double InitialZ = Ship->GetComponentLocation().Z;
		const double SinkThreshold = InitialZ - 2.0 * (2.0 * Half.Z); // initial - 2x hull height

		// Two large breaches in the two mid-length compartments (symmetric about the
		// centreline so she settles by the head, not by capsizing).
		Subsystem->Tick(1.0f / 60.0f);
		Flood->AddBreach(FVector(0, -50, -48), /*HoleAreaCm2*/ 2000.0f);
		Flood->AddBreach(FVector(0, 50, -48), /*HoleAreaCm2*/ 2000.0f);

		const int32 MaxSteps = 180 * 60; // 180 sim seconds
		double FinalZ = InitialZ;
		bool bSank = false;
		for (int32 i = 0; i < MaxSteps; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
			FinalZ = Ship->GetComponentLocation().Z;
			if (FinalZ < SinkThreshold)
			{
				bSank = true;
				break;
			}
		}
		bOk &= TestTrue(
			FString::Printf(TEXT("Ship sinks below initial-2xhull (Z=%.1f < %.1f) within 180 s"), FinalZ, SinkThreshold),
			bSank);
	}
	DestroyWorld(World);
	return bOk;
}

// Determinism: two independent worlds, identical breached buoyant ship, stepped
// identically, land on the same transform to within 1e-6. Everything the flooding
// pipeline touches is a pure function of sim state (sim clock, fixed dt, body
// pose, shared water surface) — no engine time, no unseeded randomness.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DFloodDeterminismTest, "Box3D.Water.FloodingIsDeterministic", Box3DFloodTestFlags)
bool FBox3DFloodDeterminismTest::RunTest(const FString& Parameters)
{
	using namespace Box3DFloodTestUtil;

	auto RunOnce = [](const TCHAR* Name, b3WorldTransform& OutXf)
	{
		UWorld* World = MakeWorld(Name);
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		UBox3DBodyComponent* Ship = nullptr;
		UBox3DBuoyancyComponent* Buoy = nullptr;
		UBox3DFloodingComponent* Flood = SpawnFloodingShip(
			World, FVector(200, 100, 50), 500.0f, FVector(120, -75, 30),
			EBox3DBodyType::Dynamic, Ship, Buoy);
		Buoy->LinearDragCoefficient = 3000.0f;
		Buoy->AngularDragCoefficient = 3000.0f;

		Subsystem->Tick(1.0f / 60.0f);
		Flood->AddBreach(FVector(60, 50, -45), 400.0f); // asymmetric: exercises list + weight
		for (int32 i = 0; i < 240; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		OutXf = b3Body_GetTransform(Ship->GetBodyId());
		DestroyWorld(World);
	};

	// Single worker so the comparison isolates the flooding pipeline's determinism
	// from solver thread-scheduling variance (CVar read at world creation).
	IConsoleVariable* WorkersCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("box3d.Workers"));
	const int32 OldWorkers = WorkersCVar ? WorkersCVar->GetInt() : 0;
	if (WorkersCVar) { WorkersCVar->Set(1); }

	b3WorldTransform A, B;
	RunOnce(TEXT("Box3DFloodDetA"), A);
	RunOnce(TEXT("Box3DFloodDetB"), B);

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

// Task 5.1: live-tunable combat CVar box3d.combat.FloodRateScale multiplies each
// breach's Torricelli inflow PER STEP (read at the use site, not once at world
// creation). With a kinematic hull frozen below a fixed surface the per-step
// inflow is constant (head fixed, fill stays << capacity), so total fill after N
// steps is linear in the scale: scale 0 -> fill frozen, scale 2 -> ~2x the
// scale-1 baseline. Three fresh equal-length runs isolate the per-step rate. The
// prior CVar value is restored at the end so other tests keep the default (1.0).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCombatFloodRateTest, "Box3D.Combat.CVarScalesFloodRate", Box3DFloodTestFlags)
bool FBox3DCombatFloodRateTest::RunTest(const FString& Parameters)
{
	using namespace Box3DFloodTestUtil;

	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("box3d.combat.FloodRateScale"));
	if (!TestNotNull(TEXT("box3d.combat.FloodRateScale is registered"), CVar))
	{
		return false;
	}
	const float OldScale = CVar->GetFloat();

	// Fresh world, N steps at a given FloodRateScale; returns total flooded liters.
	auto RunFill = [this, CVar](const TCHAR* Name, float Scale, int32 Steps) -> double
	{
		CVar->Set(Scale);
		UWorld* World = MakeWorld(Name);
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		UBox3DBodyComponent* Body = nullptr;
		UBox3DBuoyancyComponent* Buoy = nullptr;
		UBox3DFloodingComponent* Flood = SpawnFloodingShip(
			World, FVector(200, 100, 60), /*Density*/ 500.0f, FVector(0, 0, 0),
			EBox3DBodyType::Kinematic, Body, Buoy);
		Buoy->WaterLevelZ = 100.0f; // 1 m head over the frozen hull
		Flood->PumpRateLitersPerS = 0.0f;

		Subsystem->Tick(1.0f / 60.0f); // arm before the breach maps to a compartment
		Flood->AddBreach(FVector(0, 0, 0), /*HoleAreaCm2*/ 50.0f);
		for (int32 i = 0; i < Steps; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}
		const double L = Flood->GetTotalFloodedLiters();
		DestroyWorld(World);
		return L;
	};

	const int32 N = 120;
	const double F1 = RunFill(TEXT("Box3DCombatFloodScale1"), 1.0f, N);
	const double F0 = RunFill(TEXT("Box3DCombatFloodScale0"), 0.0f, N);
	const double F2 = RunFill(TEXT("Box3DCombatFloodScale2"), 2.0f, N);

	CVar->Set(OldScale); // restore: other tests depend on the default behaviour

	bool bOk = true;
	bOk &= TestTrue(FString::Printf(TEXT("baseline (scale 1) fills (%.3f L > 0)"), F1), F1 > 0.0);
	bOk &= TestTrue(FString::Printf(TEXT("scale 0 freezes the fill (%.4f L ~ 0)"), F0),
		F0 <= KINDA_SMALL_NUMBER);
	bOk &= TestTrue(
		FString::Printf(TEXT("scale 2 doubles the per-step rate (%.3f L ~ 2 * %.3f L)"), F2, F1),
		F1 > 0.0 && FMath::Abs(F2 - 2.0 * F1) <= 0.02 * (2.0 * F1));
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
