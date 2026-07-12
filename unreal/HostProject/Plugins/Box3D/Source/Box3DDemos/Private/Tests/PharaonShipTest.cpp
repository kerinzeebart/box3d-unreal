// Copyright 2026 kerinzeebart. All Rights Reserved.

// Operation Pharaon ship (sail/rudder/buoyancy) tests. Same transient-ticked-
// world pattern as PharaonFlightTest.cpp: the ship is driven by calling
// UpdateSail()/SpawnDeckCargo() directly (EnhancedInput is never simulated).
// Named Box3D.Pharaon.* so the existing "Automation RunTests Box3D" gate picks
// them up. Assertions target emergent physics: real draft, force-at-height heel,
// speed-gated steerage, and friction-coupled deck cargo — nothing is faked.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PharaonShipPawn.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DWorldSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags PharaonShipTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	constexpr float DT = 1.0f / 60.0f;

	UWorld* MakePlayWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(Name));
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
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

	// Spawn the ship with possession disabled; tuning applied before BeginPlay.
	APharaonShipPawn* SpawnShip(UWorld* World, const FVector& Location, float WaterLevelZ)
	{
		const FTransform Transform(FQuat::Identity, Location);
		APharaonShipPawn* Ship = World->SpawnActorDeferred<APharaonShipPawn>(
			APharaonShipPawn::StaticClass(), Transform);
		if (!Ship)
		{
			return nullptr;
		}
		Ship->AutoPossessPlayer = EAutoReceiveInput::Disabled;
		Ship->WaterLevelZ = WaterLevelZ;
		Ship->FinishSpawning(Transform);
		return Ship;
	}

	// Step the world with the ship's fixed-step sail update, N times.
	void StepShip(APharaonShipPawn* Ship, UBox3DWorldSubsystem* Sub, int32 Steps)
	{
		for (int32 i = 0; i < Steps; ++i)
		{
			Ship->UpdateSail(DT);
			Sub->Tick(DT);
		}
	}
}

// A ship dropped on flat water settles to a sane draft (keel partly submerged,
// deck above water) and stays upright — buoyancy geometry rights it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonShipFloatsTest, "Box3D.Pharaon.ShipFloatsUpright", PharaonShipTestFlags)
bool FPharaonShipFloatsTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonShipFloat"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnShip(World, FVector(0, 0, 60.0), /*WaterLevelZ*/ 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownWorld(World); return false; }
		bOk &= TestTrue(TEXT("Body valid"), Ship->Body && Ship->Body->HasValidBody());

		Ship->SetSailSetting(0.0f);
		Ship->SetRudderInput(0.0f);
		StepShip(Ship, Sub, 600); // 10 s to settle (a 4057 t hull settles slowly)

		const double BodyZ = Ship->GetActorLocation().Z;
		const double Draft = double(Ship->WaterLevelZ) + double(Ship->KeelHalfExtent.Z) - BodyZ;
		const FVector Up = Ship->GetActorUpVector();
		const double Vz = FMath::Abs(Ship->Body->GetLinearVelocity().Z);

		// The galleon (keel half-depth 484 cm) floats at roughly half draft on the
		// live-validated 7.6e9 cm^3 displacement, so Draft sits near the keel depth.
		bOk &= TestTrue(FString::Printf(TEXT("Draft in sane band (%.1f cm)"), Draft),
			Draft > 300.0 && Draft < 800.0);
		bOk &= TestTrue(FString::Printf(TEXT("Deck above water (bodyZ %.1f > waterline)"), BodyZ),
			BodyZ + Ship->KeelHalfExtent.Z > Ship->WaterLevelZ);
		bOk &= TestTrue(FString::Printf(TEXT("Upright (up.Z=%.3f > 0.985)"), Up.Z), Up.Z > 0.985);
		bOk &= TestTrue(FString::Printf(TEXT("Settled vertically (|vz|=%.1f cm/s)"), Vz), Vz < 40.0);
	}
	TearDownWorld(World);
	return bOk;
}

// Wind on the quarter with full sheet: forward velocity builds AND the ship
// heels toward the lee (the sail force acts above the CoM — emergent roll, no
// scripted heel). Pointing into the wind produces near-zero drive.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonSailHeelTest, "Box3D.Pharaon.SailThrustMovesAndHeels", PharaonShipTestFlags)
bool FPharaonSailHeelTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonSailHeel"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownWorld(World); return false; }
		bOk &= TestTrue(TEXT("Body valid"), Ship->Body && Ship->Body->HasValidBody());

		// This test pins the sailing-SIM model (no-regression): wind-directed drive
		// + point-of-sail stall + heel from the off-CoM couple. The shipped default
		// is now arcade helm at WindStrength 2e7, so opt back into the sim model and
		// its original 5.5e6 tuning to reproduce exactly today's heel behaviour.
		Ship->bArcadeHelm = false;
		Ship->WindStrength = 5.5e6f;
		// Wind blowing toward +X and +Y (broad reach): drives +X, heels to +Y.
		Ship->WindDirection = FVector(1.0, 0.4, 0.0);
		Ship->SetSailSetting(0.0f);
		StepShip(Ship, Sub, 120); // float first

		Ship->SetSailSetting(1.0f);
		StepShip(Ship, Sub, 360); // 6 s under sail

		const FVector Vel = Ship->Body->GetLinearVelocity();
		const FVector Up = Ship->GetActorUpVector();
		bOk &= TestTrue(FString::Printf(TEXT("Forward velocity builds (vx=%.1f cm/s)"), Vel.X), Vel.X > 40.0);
		bOk &= TestTrue(FString::Printf(TEXT("Heels to lee (up.Y=%.3f > 0)"), Up.Y), Up.Y > 0.01);
		bOk &= TestTrue(FString::Printf(TEXT("Did not capsize (up.Z=%.3f)"), Up.Z), Up.Z > 0.5);

		// Into the wind: wind toward -X, ship still points +X -> stall.
		APharaonShipPawn* Ship2 = SpawnShip(World, FVector(0, 3000.0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship2"), Ship2)) { TearDownWorld(World); return false; }
		Ship2->bArcadeHelm = false; // sim stall term must be active (arcade never stalls)
		Ship2->WindStrength = 5.5e6f;
		Ship2->WindDirection = FVector(-1.0, 0.0, 0.0);
		Ship2->SetSailSetting(1.0f);
		StepShip(Ship2, Sub, 360);
		const FVector Vel2 = Ship2->Body->GetLinearVelocity();
		bOk &= TestTrue(FString::Printf(TEXT("Into-the-wind near-zero drive (|vx|=%.1f cm/s)"),
			FMath::Abs(Vel2.X)), FMath::Abs(Vel2.X) < 20.0);
	}
	TearDownWorld(World);
	return bOk;
}

// Rudder hard over at rest barely yaws (no steerage way); the same rudder with
// way on produces a clearly larger yaw rate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonRudderTest, "Box3D.Pharaon.RudderRequiresWay", PharaonShipTestFlags)
bool FPharaonRudderTest::RunTest(const FString& Parameters)
{
	bool bOk = true;

	// --- Rudder at rest -----------------------------------------------------
	double RestYaw = 0.0;
	{
		UWorld* World = MakePlayWorld(TEXT("PharaonRudderRest"));
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem (rest)"), Sub)) { TearDownWorld(World); return false; }
		APharaonShipPawn* Ship = SpawnShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship (rest)"), Ship)) { TearDownWorld(World); return false; }
		Ship->bArcadeHelm = false; // pure speed-gated rudder (no arcade authority floor)
		Ship->RudderFullSpeedCmS = 300.0f; // original speed gate (default halved for arcade feel)
		Ship->SetSailSetting(0.0f);
		StepShip(Ship, Sub, 180); // settle
		Ship->SetRudderInput(1.0f);
		StepShip(Ship, Sub, 180); // 3 s hard-over
		RestYaw = FMath::Abs(Ship->Body->GetAngularVelocity().Z);
		TearDownWorld(World);
	}

	// --- Rudder with way on (sail astern maintains speed) -------------------
	double WayYaw = 0.0;
	{
		UWorld* World = MakePlayWorld(TEXT("PharaonRudderWay"));
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem (way)"), Sub)) { TearDownWorld(World); return false; }
		APharaonShipPawn* Ship = SpawnShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship (way)"), Ship)) { TearDownWorld(World); return false; }
		Ship->bArcadeHelm = false; // pure speed-gated rudder (no arcade authority floor)
		Ship->WindStrength = 5.5e6f;       // original sim-mode tuning this test was calibrated against
		Ship->RudderFullSpeedCmS = 300.0f; // original speed gate: "way" here must mean the OLD authority curve
		Ship->WindDirection = FVector(1.0, 0.0, 0.0); // pure astern: drive, no heel
		Ship->SetSailSetting(1.0f);
		StepShip(Ship, Sub, 180); // build way
		const double Speed = FMath::Abs(Ship->Body->GetLinearVelocity().X);
		bOk &= TestTrue(FString::Printf(TEXT("Made way before rudder (%.1f cm/s)"), Speed), Speed > 60.0);
		Ship->SetRudderInput(1.0f);
		StepShip(Ship, Sub, 180); // 3 s hard-over under way
		WayYaw = FMath::Abs(Ship->Body->GetAngularVelocity().Z);
		TearDownWorld(World);
	}

	bOk &= TestTrue(FString::Printf(TEXT("Negligible yaw at rest (%.4f rad/s)"), RestYaw), RestYaw < 0.02);
	bOk &= TestTrue(FString::Printf(TEXT("Significant yaw under way (%.4f rad/s)"), WayYaw), WayYaw > 0.05);
	bOk &= TestTrue(FString::Printf(TEXT("Steerage scales with way (%.4f >> %.4f)"), WayYaw, RestYaw),
		WayYaw > RestYaw * 4.0 + 0.02);
	return bOk;
}

// Crates lashed to the deck ride the ship as it sails straight: friction carries
// them, so they stay on the deck (above the keel top) and over the hull
// footprint rather than being left behind. THE emergent-physics assertion.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonDeckCargoTest, "Box3D.Pharaon.DeckCargoRidesShip", PharaonShipTestFlags)
bool FPharaonDeckCargoTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonDeckCargo"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownWorld(World); return false; }
		// Pin the original sailing-sim model + tuning: this test's ride/slide
		// margins were calibrated against the 5.5e6 drive, and the arcade default
		// (hull-forward drive at 2e7) would accelerate the deck ~3.6x harder.
		Ship->bArcadeHelm = false;
		Ship->WindStrength = 5.5e6f;
		Ship->WindDirection = FVector(1.0, 0.0, 0.0); // straight downwind, no heel
		Ship->SetSailSetting(0.0f);
		StepShip(Ship, Sub, 300); // settle the hull (heavy galleon settles slowly)

		const int32 Wanted = 4;
		const int32 Got = Ship->SpawnDeckCargo(Wanted);
		bOk &= TestEqual(TEXT("Spawned 4 crates"), Got, Wanted);

		// Let the crates settle onto the deck.
		StepShip(Ship, Sub, 120);

		// Collect the crate actors from the ship's own cargo manifest (a world-wide
		// ABox3DBodyActor sweep would also net the debris pool's 64 parked chunks,
		// which sit at the park depth far below the deck).
		TArray<ABox3DBodyActor*> Crates;
		for (const TWeakObjectPtr<ABox3DBodyActor>& Cargo : Ship->GetDeckCargo())
		{
			if (ABox3DBodyActor* Crate = Cargo.Get())
			{
				Crates.Add(Crate);
			}
		}
		bOk &= TestTrue(FString::Printf(TEXT("Found >= 4 crate actors (%d)"), Crates.Num()), Crates.Num() >= Wanted);

		// Sail straight for 3 s: friction must carry the crates with the ship.
		Ship->SetSailSetting(1.0f);
		StepShip(Ship, Sub, 180);

		const FTransform ShipXf = Ship->GetActorTransform();
		const double HalfL = Ship->KeelHalfExtent.X + Ship->CrateHalfExtent.X + 50.0;
		const double HalfB = Ship->KeelHalfExtent.Y + Ship->CrateHalfExtent.Y + 50.0;
		int32 Riding = 0;
		for (ABox3DBodyActor* Crate : Crates)
		{
			if (!Crate) { continue; }
			const FVector Local = ShipXf.InverseTransformPosition(Crate->GetActorLocation());
			const bool bOnDeck = Local.Z > Ship->KeelHalfExtent.Z * 0.5; // above deck-ish, not overboard
			const bool bOverHull = FMath::Abs(Local.X) < HalfL && FMath::Abs(Local.Y) < HalfB;
			if (bOnDeck && bOverHull)
			{
				++Riding;
			}
			else
			{
				AddInfo(FString::Printf(TEXT("Crate off station: local=(%.0f, %.0f, %.0f)"), Local.X, Local.Y, Local.Z));
			}
		}
		bOk &= TestTrue(FString::Printf(TEXT("All crates ride the moving deck (%d/%d)"), Riding, Crates.Num()),
			Riding == Crates.Num() && Riding >= Wanted);
	}
	TearDownWorld(World);
	return bOk;
}

// Damage-driven fracture: driving HullDamage past successive
// (HullDamageThreshold * FracturePerDamageFrac) multiples detaches ship parts in
// table order, each as a live Box3D body actor. Functional float/sink split: a
// detached mast (wood + buoyancy) settles near the water while the detached anchor
// (iron, no buoyancy) keeps descending. Art-pack-free: the parts spawn engine-cube
// bodies in CI, so physics is identical with or without the showcase meshes.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonShipPartsFractureTest, "Box3D.Pharaon.ShipPartsFractureUnderDamage", PharaonShipTestFlags)
bool FPharaonShipPartsFractureTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonShipPartsFracture"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnShip(World, FVector(0, 0, 60.0), /*WaterLevelZ*/ 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownWorld(World); return false; }
		bOk &= TestTrue(TEXT("Body valid"), Ship->Body && Ship->Body->HasValidBody());

		// Settle the hull briefly (no sail input).
		Ship->SetSailSetting(0.0f);
		Ship->SetRudderInput(0.0f);
		StepShip(Ship, Sub, 60);

		bOk &= TestEqual(TEXT("No parts fractured at start"), Ship->GetFracturedPartCount(), 0);

		// The damage ladder is MASTS-ONLY now (wheel + anchor moved to direct-hit-only,
		// brief DECKPARTS §1). Each ApplyHullDamage of one fracture-step crosses one more
		// multiple, detaching the next MAST in table order (0, 1, 2); past the 3 masts the
		// ladder sheds nothing.
		const float FractureStep = Ship->HullDamageThreshold * Ship->FracturePerDamageFrac;
		bOk &= TestTrue(TEXT("Fracture step positive"), FractureStep > 0.0f);
		for (int32 k = 1; k <= 3; ++k)
		{
			Ship->ApplyHullDamage(FractureStep * 1.01f);
			bOk &= TestEqual(FString::Printf(TEXT("After %d crossings, %d masts detached"), k, k),
				Ship->GetFracturedPartCount(), k);
		}
		// A further crossing sheds nothing — the wheel + anchor are OFF the ladder.
		Ship->ApplyHullDamage(FractureStep * 1.01f);
		bOk &= TestEqual(TEXT("Damage ladder is masts-only"), Ship->GetFracturedPartCount(), 3);
		bOk &= TestFalse(TEXT("Wheel not shed by accumulated damage"), Ship->IsPartFractured(3));
		bOk &= TestFalse(TEXT("Anchor not shed by accumulated damage"), Ship->IsPartFractured(4));

		// Wheel + anchor shed only on a DIRECT hit — detach them explicitly to complete
		// the set (they dangle from a revolute hinge that auto-breaks after
		// DeckPartDangleSeconds of sim time, ticked by UpdateSail below).
		Ship->DetachDeckPart(3, FVector(0.0, 1.0, 0.0));
		Ship->DetachDeckPart(4, FVector(0.0, -1.0, 0.0));
		bOk &= TestEqual(TEXT("Direct hits shed the wheel + anchor"),
			Ship->GetFracturedPartCount(), int32(APharaonShipPawn::NumShipParts));

		// Every part detached as a live body actor with a valid Box3D body.
		int32 ValidBodies = 0;
		for (int32 i = 0; i < APharaonShipPawn::NumShipParts; ++i)
		{
			bOk &= TestTrue(FString::Printf(TEXT("Part %d flagged fractured"), i), Ship->IsPartFractured(i));
			ABox3DBodyActor* PartActor = Ship->GetFracturedPartActor(i);
			if (PartActor && PartActor->GetBodyComponent() && PartActor->GetBodyComponent()->HasValidBody())
			{
				++ValidBodies;
			}
			else
			{
				AddError(FString::Printf(TEXT("Part %d has no live body actor"), i));
			}
		}
		bOk &= TestEqual(TEXT("All parts spawned live bodies"), ValidBodies, int32(APharaonShipPawn::NumShipParts));

		// Fracturing again is idempotent — no duplicate bodies.
		Ship->FractureShipPart(0, FVector(0, 0, 100));
		bOk &= TestEqual(TEXT("Re-fracturing a detached part is a no-op"),
			Ship->GetFracturedPartCount(), int32(APharaonShipPawn::NumShipParts));

		// Functional float/sink split. Part 0 is a wood mast (buoyant); part 4 is the
		// iron anchor (no buoyancy). Record start Z, then simulate.
		ABox3DBodyActor* Mast = Ship->GetFracturedPartActor(0);
		ABox3DBodyActor* Anchor = Ship->GetFracturedPartActor(4);
		if (!TestNotNull(TEXT("Mast actor"), Mast) || !TestNotNull(TEXT("Anchor actor"), Anchor))
		{
			TearDownWorld(World);
			return false;
		}
		const double AnchorStartZ = Anchor->GetActorLocation().Z;

		// 10 s of simulation (buoyancy/gravity applied post-step). UpdateSail is stepped
		// too so the anchor's dangling hinge auto-breaks (~4 s), freeing the iron anchor
		// to sink; the wood mast (free-flying from the ladder) floats on its buoyancy.
		for (int32 Step = 0; Step < 600; ++Step)
		{
			Ship->UpdateSail(DT);
			Sub->Tick(DT);
		}

		const double MastZ = Mast->GetActorLocation().Z;
		const double AnchorZ = Anchor->GetActorLocation().Z;

		// Water is at Z=0. The wood mast must NOT have sunk like a stone; the iron
		// anchor must have descended well below the water and below the mast.
		bOk &= TestTrue(FString::Printf(TEXT("Wood mast floats near water (Z=%.0f > -800)"), MastZ), MastZ > -800.0);
		bOk &= TestTrue(FString::Printf(TEXT("Iron anchor sinks below water (Z=%.0f < -1500)"), AnchorZ), AnchorZ < -1500.0);
		bOk &= TestTrue(FString::Printf(TEXT("Anchor descended from start (%.0f < %.0f)"), AnchorZ, AnchorStartZ),
			AnchorZ < AnchorStartZ - 1000.0);
		bOk &= TestTrue(FString::Printf(TEXT("Anchor sits well below the floating mast (%.0f << %.0f)"), AnchorZ, MastZ),
			AnchorZ < MastZ - 800.0);
	}
	TearDownWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
