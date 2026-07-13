// Copyright 2026 kerinzeebart. All Rights Reserved.

// Operation Pharaon hostile man-o'-war tests: a gunner ship pounds an enemy
// APharaonEnemyShip with scripted battery volleys until the enemy's flooding
// crosses into the sinking state, and the enemy then PHYSICALLY founders (Z
// drops well below its settled draft) — not just a delegate flag; and the enemy
// AI opens fire on the correct broadside only when a target is abeam and in
// range. Same transient-ticked-world pattern as PharaonCannonTest.cpp — actors
// are driven through their fixed-step entry points (UpdateSail/FireAtWorldLocation)
// alongside the subsystem tick; EnhancedInput is never simulated. Named
// Box3D.Pharaon.* so the "Automation RunTests Box3D" gate picks them up.
//
// Time compression (honest, per Box3D.Water.ShipSinksWhenBreached): the galleon's
// hull AABB gives an enormous flood capacity, so cannon-sized holes would take
// hours of sim to cross 0.5 capacity. The enemy's breach areas are sized WAY up
// and its bilge pump zeroed for the test so a true emergent sink (net water
// weight > buoyancy) completes in seconds of wall-clock. The full combat pipeline
// (fire -> hit -> HandleHullHit -> AddBreach -> flooding -> lost displacement +
// water weight -> founder) runs exactly as shipped; only the ingress RATE is
// exaggerated.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PharaonBreachListener.h"
#include "PharaonCannonball.h"
#include "PharaonEnemyShip.h"
#include "PharaonHullFragmentPoolComponent.h"
#include "PharaonResourceComponent.h"
#include "PharaonSalvage.h"
#include "PharaonShipPawn.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DDebrisPoolComponent.h"
#include "Box3DFloodingComponent.h"
#include "Box3DRevoluteJointComponent.h"
#include "Box3DWorldSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags PharaonEnemyTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	constexpr float DT = 1.0f / 60.0f;

	UWorld* MakeEnemyPlayWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(Name));
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	void TearDownEnemyWorld(UWorld* World)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}

	APharaonShipPawn* SpawnGunner(UWorld* World, const FVector& Location, float WaterLevelZ)
	{
		const FTransform Xf(FQuat::Identity, Location);
		APharaonShipPawn* Ship = World->SpawnActorDeferred<APharaonShipPawn>(APharaonShipPawn::StaticClass(), Xf);
		if (!Ship)
		{
			return nullptr;
		}
		Ship->AutoPossessPlayer = EAutoReceiveInput::Disabled;
		Ship->WaterLevelZ = WaterLevelZ;
		Ship->FinishSpawning(Xf);
		return Ship;
	}

	// A bare AActor has no root component, so SetActorLocation is a silent no-op
	// (GetActorLocation stays at the origin). Give the target a scene root so it
	// actually sits where we put it.
	AActor* SpawnTargetAt(UWorld* World, const FVector& Location)
	{
		AActor* Target = World->SpawnActor<AActor>();
		if (!Target)
		{
			return nullptr;
		}
		USceneComponent* Root = NewObject<USceneComponent>(Target, TEXT("Root"));
		Target->SetRootComponent(Root);
		Root->RegisterComponent();
		Target->SetActorLocation(Location);
		return Target;
	}

	APharaonEnemyShip* SpawnEnemy(UWorld* World, const FVector& Location, float WaterLevelZ,
		bool bUseGeometryCollectionCompatibility = false)
	{
		const FTransform Xf(FQuat::Identity, Location);
		APharaonEnemyShip* Enemy = World->SpawnActorDeferred<APharaonEnemyShip>(APharaonEnemyShip::StaticClass(), Xf);
		if (!Enemy)
		{
			return nullptr;
		}
		Enemy->WaterLevelZ = WaterLevelZ;
		Enemy->bUseGeometryCollectionFractureCompatibility = bUseGeometryCollectionCompatibility;
		Enemy->FinishSpawning(Xf);
		return Enemy;
	}

	APharaonCannonball* SpawnArmorRound(UWorld* World, const FVector& Location = FVector::ZeroVector,
		const FVector& Velocity = FVector::ZeroVector)
	{
		const FTransform Xf(FQuat::Identity, Location);
		APharaonCannonball* Ball = World->SpawnActorDeferred<APharaonCannonball>(APharaonCannonball::StaticClass(), Xf);
		if (Ball)
		{
			Ball->Body->InitialLinearVelocity = Velocity;
			Ball->FinishSpawning(Xf);
		}
		return Ball;
	}

	struct FStructuralRetirementOutcome
	{
		int32 Breaches = 0;
		int32 DetachedPanels = 0;
		int32 ContactHitEvents = 0;
		int32 ValidRoundFollowingPreSteps = 0;
		bool bRoundRetired = false;
		FVector EnemyVelocity = FVector::ZeroVector;
	};

	FStructuralRetirementOutcome RunStructuralRetirementScenario(bool bBatched)
	{
		UWorld* World = MakeEnemyPlayWorld(bBatched
			? TEXT("PharaonStructuralRetirementBatched")
			: TEXT("PharaonStructuralRetirementSequential"));
		FStructuralRetirementOutcome Outcome;
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		APharaonEnemyShip* Enemy = SpawnEnemy(World, FVector(0.0, 0.0, 60.0), 0.0f);
		if (!Subsystem || !Enemy)
		{
			TearDownEnemyWorld(World);
			return Outcome;
		}
		Enemy->bHasWaypoint = false;
		Subsystem->Tick(DT);

		const FTransform Pose = Enemy->Body->GetCurrentFixedStepTransform();
		const FVector UpperLocal(0.0, Enemy->KeelHalfExtent.Y + 120.0, Enemy->KeelHalfExtent.Z * 0.5);
		APharaonCannonball* Ball = SpawnArmorRound(
			World, Pose.TransformPosition(UpperLocal), FVector(0.0, -1200.0, 0.0));
		if (!Ball)
		{
			TearDownEnemyWorld(World);
			return Outcome;
		}

		const FDelegateHandle ContactHandle = Subsystem->OnContactEvents.AddLambda(
			[&Outcome](UBox3DWorldSubsystem&, const b3ContactEvents& Events)
			{
				Outcome.ContactHitEvents += Events.hitCount;
			});
		const FDelegateHandle PreStepHandle = Subsystem->OnPreStep.AddLambda(
			[Enemy, Ball, &Outcome](UBox3DWorldSubsystem&, int64)
			{
				if (Enemy->GetHullBreachCount() > 0 && IsValid(Ball))
				{
					++Outcome.ValidRoundFollowingPreSteps;
				}
			});

		constexpr int32 FixedSteps = 15;
		if (bBatched)
		{
			Subsystem->Tick(DT * FixedSteps);
			if (IsValid(Ball))
			{
				Ball->Tick(DT * FixedSteps);
			}
		}
		else
		{
			for (int32 Step = 0; Step < FixedSteps; ++Step)
			{
				Subsystem->Tick(DT);
				if (IsValid(Ball))
				{
					Ball->Tick(DT);
				}
			}
		}

		Subsystem->OnContactEvents.Remove(ContactHandle);
		Subsystem->OnPreStep.Remove(PreStepHandle);
		Outcome.Breaches = Enemy->GetHullBreachCount();
		Outcome.DetachedPanels = Enemy->GetDetachedArmorPanelCount();
		Outcome.bRoundRetired = !IsValid(Ball);
		Outcome.EnemyVelocity = Enemy->Body->GetLinearVelocity();
		TearDownEnemyWorld(World);
		return Outcome;
	}
}

// Hull chunk selection must never collapse an arbitrary large section of the
// render-only Geometry Collection. This pure test covers the live visibility
// defect: invalid/hidden leaves, tiny slivers, oversized leaves, and candidates
// that would exceed the per-hit visible-area budget are rejected before the
// source GC is touched. Eligible leaves are selected nearest-first with their
// transform index as the deterministic tie-break.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonHullLeafSelectionTest, "Box3D.Pharaon.HullLeafSelection", PharaonEnemyTestFlags)
bool FPharaonHullLeafSelectionTest::RunTest(const FString& Parameters)
{
	TArray<FPharaonHullLeafCandidate> Candidates;
	Candidates.Add({ 7, FVector(100.0, 0.0, 0.0), FVector(120.0, 40.0, 20.0), true });  // eligible, area 4800
	Candidates.Add({ 3, FVector(100.0, 0.0, 0.0), FVector(100.0, 40.0, 20.0), true });  // eligible, area 4000; tie wins
	Candidates.Add({ 9, FVector(10.0, 0.0, 0.0), FVector(900.0, 500.0, 300.0), true }); // oversized hull section
	Candidates.Add({ 2, FVector(20.0, 0.0, 0.0), FVector(4.0, 3.0, 2.0), true });       // tiny sliver
	Candidates.Add({ 1, FVector(5.0, 0.0, 0.0), FVector(80.0, 30.0, 15.0), false });   // hidden/ineligible
	Candidates.Add({ 8, FVector(200.0, 0.0, 0.0), FVector(110.0, 40.0, 20.0), true }); // would exceed budget

	const TArray<int32> Selected = APharaonEnemyShip::SelectHullLeafCandidates(
		Candidates, FVector::ZeroVector, /*MaxCount*/ 3,
		/*MinLongestDimensionCm*/ 10.0f, /*MaxLongestDimensionCm*/ 500.0f,
		/*MaxTotalAreaCm2*/ 9000.0f);

	bool bOk = true;
	bOk &= TestEqual(TEXT("Only two leaves fit the visibility budget"), Selected.Num(), 2);
	if (Selected.Num() == 2)
	{
		bOk &= TestEqual(TEXT("Stable tie-break selects lower transform index first"), Selected[0], 3);
		bOk &= TestEqual(TEXT("Second eligible leaf selected"), Selected[1], 7);
	}
	bOk &= TestFalse(TEXT("Oversized leaf rejected"), Selected.Contains(9));
	bOk &= TestFalse(TEXT("Tiny leaf rejected"), Selected.Contains(2));
	bOk &= TestFalse(TEXT("Hidden leaf rejected"), Selected.Contains(1));
	bOk &= TestFalse(TEXT("Area-budget overflow rejected"), Selected.Contains(8));
	return bOk;
}

// Source GC visibility is conditional on physical-fragment activation. A pool
// that has no rest collection/slots must fail cleanly and leave its active count
// at zero; ReleaseHullChunksNear uses this return value as the hide/no-hide gate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonHullFragmentActivationAtomicTest, "Box3D.Pharaon.HullFragmentActivationAtomic", PharaonEnemyTestFlags)
bool FPharaonHullFragmentActivationAtomicTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeEnemyPlayWorld(TEXT("PharaonFragmentAtomic"));
	bool bOk = true;
	{
		AActor* Owner = World->SpawnActor<AActor>();
		UPharaonHullFragmentPoolComponent* Pool = NewObject<UPharaonHullFragmentPoolComponent>(Owner);
		Owner->AddInstanceComponent(Pool);
		Pool->RegisterComponent();

		FPharaonHullFragmentActivation Activation;
		Activation.TransformIndex = 7;
		Activation.WorldCentroid = FVector(0.0, 0.0, 500.0);
		Activation.WorldSizeCm = FVector(120.0, 40.0, 20.0);
		Activation.SourceComponentTransform = FTransform::Identity;
		Activation.InitialLinearVelocityCmS = FVector(300.0, 0.0, 100.0);

		bOk &= TestFalse(TEXT("Uninitialized pool rejects activation"), Pool->ActivateFragment(Activation));
		bOk &= TestEqual(TEXT("Failed activation creates no active fragment"), Pool->GetActiveFragmentCount(), 0);
	}
	TearDownEnemyWorld(World);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonHullFragmentWaterloggingTest, "Box3D.Pharaon.HullFragmentWaterlogsThenSinks", PharaonEnemyTestFlags)
bool FPharaonHullFragmentWaterloggingTest::RunTest(const FString& Parameters)
{
	bool bOk = true;
	bOk &= TestEqual(TEXT("Dry fragment retains full displacement"),
		UPharaonHullFragmentPoolComponent::EvaluateWaterloggedBuoyancyScale(-1.0, 50.0, 3.0f, 18.0f, 0.15f), 1.0f);
	bOk &= TestEqual(TEXT("Immersed fragment remains buoyant during delay"),
		UPharaonHullFragmentPoolComponent::EvaluateWaterloggedBuoyancyScale(10.0, 12.0, 3.0f, 18.0f, 0.15f), 1.0f);
	bOk &= TestTrue(TEXT("Displacement decays after waterlogging delay"),
		UPharaonHullFragmentPoolComponent::EvaluateWaterloggedBuoyancyScale(10.0, 22.0, 3.0f, 18.0f, 0.15f) < 1.0f);
	bOk &= TestEqual(TEXT("Foundered fragment reaches configured displacement"),
		UPharaonHullFragmentPoolComponent::EvaluateWaterloggedBuoyancyScale(10.0, 60.0, 3.0f, 18.0f, 0.15f), 0.15f);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonHullFragmentPhysicsPolicyTest,
	"Box3D.Pharaon.HullFragmentPhysicsPolicy", PharaonEnemyTestFlags)
bool FPharaonHullFragmentPhysicsPolicyTest::RunTest(const FString& Parameters)
{
	bool bOk = true;
	const FVector MinHalfExtent(8.0, 8.0, 5.0);
	const FVector MaxHalfExtent(180.0, 90.0, 45.0);

	bOk &= TestTrue(TEXT("Leaf proxy uses half of the measured GC bounds"),
		UPharaonHullFragmentPoolComponent::ComputeProxyHalfExtent(
			FVector(120.0, 40.0, 20.0), MinHalfExtent, MaxHalfExtent)
			.Equals(FVector(60.0, 20.0, 10.0)));
	bOk &= TestTrue(TEXT("Tiny leaf proxy clamps to the collision minimum"),
		UPharaonHullFragmentPoolComponent::ComputeProxyHalfExtent(
			FVector(2.0, 4.0, 6.0), MinHalfExtent, MaxHalfExtent)
			.Equals(MinHalfExtent));
	bOk &= TestTrue(TEXT("Huge leaf proxy clamps to the collision maximum"),
		UPharaonHullFragmentPoolComponent::ComputeProxyHalfExtent(
			FVector(1000.0, 1000.0, 1000.0), MinHalfExtent, MaxHalfExtent)
			.Equals(MaxHalfExtent));

	FPharaonHullFragmentActivation LowTier;
	LowTier.WorldCentroid = FVector(100.0, 0.0, 20.0);
	LowTier.ImpactPoint = FVector::ZeroVector;
	LowTier.ImpactNormal = FVector(1.0, 0.0, 0.0);
	LowTier.InitialLinearVelocityCmS = FVector(300.0, 0.0, 0.0);
	LowTier.ShipVelocityCmS = FVector(40.0, 25.0, 0.0);
	LowTier.Tier = 1;
	FPharaonHullFragmentActivation HighTier = LowTier;
	HighTier.Tier = 3;

	const FVector LowVelocity = UPharaonHullFragmentPoolComponent::ComputeLaunchVelocity(LowTier);
	const FVector HighVelocity = UPharaonHullFragmentPoolComponent::ComputeLaunchVelocity(HighTier);
	bOk &= TestTrue(TEXT("Fragment inherits the moving ship velocity"), LowVelocity.Y >= LowTier.ShipVelocityCmS.Y);
	bOk &= TestTrue(TEXT("Fragment launches away from the impact"),
		FVector::DotProduct(LowVelocity - LowTier.ShipVelocityCmS, FVector::ForwardVector) > 0.0);
	bOk &= TestTrue(TEXT("Higher damage tiers add more vertical lift"), HighVelocity.Z > LowVelocity.Z);

	bOk &= TestFalse(TEXT("Live shallow fragment is retained"),
		UPharaonHullFragmentPoolComponent::ShouldReclaim(10.0, 20.0, -50.0, 0.0, 30.0f, 500.0f));
	bOk &= TestTrue(TEXT("Fragment is reclaimed after its maximum lifetime"),
		UPharaonHullFragmentPoolComponent::ShouldReclaim(10.0, 41.0, -50.0, 0.0, 30.0f, 500.0f));
	bOk &= TestTrue(TEXT("Deeply sunk fragment is reclaimed before timeout"),
		UPharaonHullFragmentPoolComponent::ShouldReclaim(10.0, 20.0, -501.0, 0.0, 30.0f, 500.0f));
	bOk &= TestTrue(TEXT("Last free logical slot admits a fragment"),
		UPharaonHullFragmentPoolComponent::HasAvailableSlot(23, 24));
	bOk &= TestFalse(TEXT("Full logical pool rejects another fragment"),
		UPharaonHullFragmentPoolComponent::HasAvailableSlot(24, 24));
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonDirectHitFragmentCountTest,
	"Box3D.Pharaon.DirectHitFragmentCount", PharaonEnemyTestFlags)
bool FPharaonDirectHitFragmentCountTest::RunTest(const FString& Parameters)
{
	bool bOk = true;
	bOk &= TestEqual(TEXT("Light cannon hit releases two leaves"),
		APharaonEnemyShip::GetDirectHitFragmentCount(1), 2);
	bOk &= TestEqual(TEXT("Medium cannon hit releases three leaves"),
		APharaonEnemyShip::GetDirectHitFragmentCount(2), 3);
	bOk &= TestEqual(TEXT("Heavy cannon hit releases four leaves"),
		APharaonEnemyShip::GetDirectHitFragmentCount(3), 4);
	return bOk;
}

// Scripted battery volleys sink a hostile man-o'-war. A gunner hull anchored 30 m
// off the enemy's beam fires aimed broadsides (re-firing as each side reloads)
// into the enemy's waterline; within the sim-step budget the enemy's flooding
// crosses into the SINKING state AND the enemy physically founders — its hull Z
// drops well below its settled draft. Fail clearly if she never goes down.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonEnemySinksTest, "Box3D.Pharaon.EnemyShipSinksAfterBroadsides", PharaonEnemyTestFlags)
bool FPharaonEnemySinksTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeEnemyPlayWorld(TEXT("PharaonEnemySinks"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownEnemyWorld(World); return false; }

		// Gunner at the origin; enemy 30 m off her starboard beam (both unrotated:
		// forward +X, starboard +Y), on flat water.
		APharaonShipPawn* Gunner = SpawnGunner(World, FVector(0, 0, 60.0), 0.0f);
		APharaonEnemyShip* Enemy = SpawnEnemy(World, FVector(0, 3000.0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Gunner"), Gunner) || !TestNotNull(TEXT("Enemy"), Enemy))
		{
			TearDownEnemyWorld(World);
			return false;
		}
		if (!TestNotNull(TEXT("Enemy flooding"), Enemy->Flooding.Get()))
		{
			TearDownEnemyWorld(World);
			return false;
		}

		// Time-compress the sink: huge breach holes + no pump (see file header).
		Enemy->BreachAreaSmallCm2 = 3.0e6f;
		Enemy->BreachAreaMediumCm2 = 3.0e6f;
		Enemy->BreachAreaLargeCm2 = 3.0e6f;
		Enemy->Flooding->PumpRateLitersPerS = 0.0f;
		Enemy->Flooding->CompartmentGrid = FIntPoint(1, 1);
		// This test is about cannon flooding, not secondary wreckage contacts. Carry
		// enough rounds to keep firing after debris is correctly excluded from the
		// structural-damage pipeline.
		Gunner->Resources->AmmoCapacity = 120;
		Gunner->Resources->SetAmmo(120);

		// Watch the enemy's sinking-state delegate (dynamic delegates need a UObject).
		UPharaonSinkListener* Sink = NewObject<UPharaonSinkListener>();
		Enemy->Flooding->OnSinkingStateChanged.AddDynamic(Sink, &UPharaonSinkListener::OnSinkStateChanged);

		// Settle both hulls to their draft so we measure the sink from a quiet ship.
		Gunner->SetSailSetting(0.0f);
		Gunner->SetRudderInput(0.0f);
		for (int32 i = 0; i < 300; ++i)
		{
			Gunner->UpdateSail(DT);
			Sub->Tick(DT);
		}
		const double SettledZ = Enemy->GetActorLocation().Z;

		// Aim just short of the enemy's near (gunner-side, -Y) face at the waterline,
		// so the descending round crosses her hull below the surface where the water
		// can get in. Re-aimed each volley off the enemy's LIVE position (received
		// hits knock her around). Fire as fast as the crews reload.
		const double NearBeamOffset = double(Enemy->KeelHalfExtent.Y) + 300.0;
		bool bCrossedSinking = false;
		const int32 MaxSteps = 180 * 60; // 180 sim seconds is a generous ceiling
		int32 StepsToSink = 0;
		for (int32 i = 0; i < MaxSteps && !bCrossedSinking; ++i)
		{
			Gunner->UpdateSail(DT); // ticks the reload clocks
			const FVector EnemyLoc = Enemy->GetActorLocation();
			const FVector AimAt(EnemyLoc.X, EnemyLoc.Y - NearBeamOffset, double(Gunner->WaterLevelZ));
			if (Gunner->GetReloadRemaining(+1) <= 0.0f)
			{
				Gunner->FireAtWorldLocation(AimAt);
			}
			Sub->Tick(DT);
			++StepsToSink;
			if (Sink->bSinking)
			{
				bCrossedSinking = true;
			}
		}

		bOk &= TestTrue(FString::Printf(TEXT("Enemy crossed into the sinking state within budget (%.1f s)"),
			StepsToSink * DT), bCrossedSinking);

		if (bCrossedSinking)
		{
			// Let her founder: step on so the flood carries her down, then confirm the
			// PHYSICAL sink (Z well below the settled draft), not merely the flag.
			for (int32 i = 0; i < 300; ++i)
			{
				Sub->Tick(DT);
			}
			const double FinalZ = Enemy->GetActorLocation().Z;
			const double SinkThreshold = SettledZ - 2.0 * double(Enemy->KeelHalfExtent.Z); // draft - full keel height
			bOk &= TestTrue(
				FString::Printf(TEXT("Enemy physically founders (Z=%.0f < %.0f cm, settled %.0f)"), FinalZ, SinkThreshold, SettledZ),
				FinalZ < SinkThreshold);
		}
	}
	TearDownEnemyWorld(World);
	return bOk;
}

// The enemy AI fires the CORRECT broadside only when a target is abeam and in
// range: a target off the starboard beam draws a starboard salvo (ammo spent,
// starboard reload armed, rounds airborne); a target dead ahead draws nothing.
// Deterministic — driven straight through the fixed-step UpdateSail, no random.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonEnemyFiresAbeamTest, "Box3D.Pharaon.EnemyShipFiresBroadsideWhenAbeam", PharaonEnemyTestFlags)
bool FPharaonEnemyFiresAbeamTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeEnemyPlayWorld(TEXT("PharaonEnemyFires"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownEnemyWorld(World); return false; }

		APharaonEnemyShip* Enemy = SpawnEnemy(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Enemy"), Enemy) || !TestNotNull(TEXT("Enemy resources"), Enemy->Resources.Get()))
		{
			TearDownEnemyWorld(World);
			return false;
		}
		Enemy->bHasWaypoint = false; // hold station; only the guns are under test

		// Settle to draft.
		for (int32 i = 0; i < 200; ++i)
		{
			Enemy->UpdateSail(DT);
			Sub->Tick(DT);
		}

		// Targets are placed off the enemy's OWN forward/right vectors (a free hull
		// settles with a little heading drift, so the test must not assume world
		// axes) — this isolates the AI's abeam/side logic from the settled heading.
		FVector Fwd = Enemy->GetActorForwardVector();
		Fwd.Z = 0.0;
		Fwd = Fwd.GetSafeNormal();

		// (a) A target DEAD AHEAD (bow bearing) — the AI must hold fire.
		AActor* Ahead = SpawnTargetAt(World, Enemy->GetActorLocation() + Fwd * 6000.0);
		if (!TestNotNull(TEXT("Ahead target"), Ahead)) { TearDownEnemyWorld(World); return false; }
		Enemy->TargetActor = Ahead;
		bOk &= TestEqual(TEXT("Target ahead => no engagement side"), Enemy->GetEngagementSide(), 0);
		const int32 AmmoBeforeAhead = Enemy->Resources->GetAmmo();
		for (int32 i = 0; i < 120; ++i)
		{
			Enemy->UpdateSail(DT);
			Sub->Tick(DT);
		}
		bOk &= TestEqual(TEXT("Bow-on target draws no fire (ammo unchanged)"),
			Enemy->Resources->GetAmmo(), AmmoBeforeAhead);

		// (b) A target off the STARBOARD beam (+Right), in range — a starboard salvo.
		// Recompute the beam off the enemy's CURRENT heading (she drifts as she sits).
		FVector Right = Enemy->GetActorRightVector();
		Right.Z = 0.0;
		Right = Right.GetSafeNormal();
		AActor* Abeam = SpawnTargetAt(World, Enemy->GetActorLocation() + Right * 6000.0);
		if (!TestNotNull(TEXT("Abeam target"), Abeam)) { TearDownEnemyWorld(World); return false; }
		Enemy->TargetActor = Abeam;
		bOk &= TestEqual(TEXT("Beam target => starboard engagement side"), Enemy->GetEngagementSide(), 1);

		const int32 AmmoBeforeAbeam = Enemy->Resources->GetAmmo();
		// One step is enough: UpdateSail runs the AI which fires the ready battery.
		Enemy->UpdateSail(DT);
		bOk &= TestTrue(FString::Printf(TEXT("Beam target draws a salvo (ammo %d -> %d)"),
			AmmoBeforeAbeam, Enemy->Resources->GetAmmo()), Enemy->Resources->GetAmmo() < AmmoBeforeAbeam);
		bOk &= TestTrue(FString::Printf(TEXT("Starboard reload armed (%.1f s)"), Enemy->GetReloadRemaining(+1)),
			Enemy->GetReloadRemaining(+1) > 0.0f);
		bOk &= TestEqual(TEXT("Port battery unfired"), Enemy->GetReloadRemaining(-1), 0.0f);

		int32 Balls = 0;
		for (TActorIterator<APharaonCannonball> It(World); It; ++It)
		{
			++Balls;
		}
		bOk &= TestEqual(TEXT("One round per starboard gun airborne"), Balls, Enemy->NumGunsPerSide);
	}
	TearDownEnemyWorld(World);
	return bOk;
}

// Real cannonball identity routes accepted hull hits through modular armor. Upper
// panels release on the first light hit, lower panels on the second light hit, and
// tier-three damage releases lower panels immediately. A non-cannon structural hit
// still books the shared breach path but must not consume armor health.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonCannonHitsDetachArmorTest,
	"Box3D.Pharaon.CannonHitsDetachModularArmor", PharaonEnemyTestFlags)
bool FPharaonCannonHitsDetachArmorTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeEnemyPlayWorld(TEXT("PharaonCannonArmor"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownEnemyWorld(World); return false; }

		APharaonEnemyShip* UpperEnemy = SpawnEnemy(World, FVector(0, 0, 60.0), 0.0f);
		APharaonEnemyShip* LowerEnemy = SpawnEnemy(World, FVector(12000, 0, 60.0), 0.0f);
		APharaonEnemyShip* HeavyEnemy = SpawnEnemy(World, FVector(24000, 0, 60.0), 0.0f);
		APharaonCannonball* UpperBall = SpawnArmorRound(World);
		APharaonCannonball* LowerBallOne = SpawnArmorRound(World);
		APharaonCannonball* LowerBallTwo = SpawnArmorRound(World);
		APharaonCannonball* HeavyBall = SpawnArmorRound(World);
		if (!TestNotNull(TEXT("Upper enemy"), UpperEnemy)
			|| !TestNotNull(TEXT("Lower enemy"), LowerEnemy)
			|| !TestNotNull(TEXT("Heavy enemy"), HeavyEnemy)
			|| !TestNotNull(TEXT("Upper cannonball"), UpperBall)
			|| !TestNotNull(TEXT("First lower cannonball"), LowerBallOne)
			|| !TestNotNull(TEXT("Second lower cannonball"), LowerBallTwo)
			|| !TestNotNull(TEXT("Heavy cannonball"), HeavyBall))
		{
			TearDownEnemyWorld(World);
			return false;
		}
		for (APharaonEnemyShip* Enemy : { UpperEnemy, LowerEnemy, HeavyEnemy })
		{
			Enemy->bHasWaypoint = false;
		}

		// Establish valid bodies and the exact fixed-step pose used by armor routing.
		for (int32 i = 0; i < 2; ++i) { Sub->Tick(DT); }
		const FVector Normal(0.0, -1.0, 0.0);

		const FVector UpperLocal(0.0, UpperEnemy->KeelHalfExtent.Y, UpperEnemy->KeelHalfExtent.Z * 0.5);
		const FVector UpperImpact = UpperEnemy->Body->GetCurrentFixedStepTransform().TransformPosition(UpperLocal);
		const int32 UpperBefore = UpperEnemy->GetDetachedArmorPanelCount();
		UpperEnemy->HandleHullHit(UpperBall, UpperImpact, Normal, UpperEnemy->BreachSpeedSmall + 100.0f);
		bOk &= TestEqual(TEXT("Direct cannon hit detaches upper armor immediately"),
			UpperEnemy->GetDetachedArmorPanelCount(), UpperBefore + 1);
		bOk &= TestTrue(TEXT("Static hull remains visible"), UpperEnemy->HullMesh->IsVisible());

		const FVector LowerLocal(0.0, LowerEnemy->KeelHalfExtent.Y, -LowerEnemy->KeelHalfExtent.Z * 0.5);
		const FVector LowerImpact = LowerEnemy->Body->GetCurrentFixedStepTransform().TransformPosition(LowerLocal);
		const int32 LowerComp = LowerEnemy->Flooding->GetCompartmentForLocalPoint(LowerLocal);
		LowerEnemy->HeavyDebrisSmall = 0;
		LowerEnemy->HeavyDebrisMedium = 0;
		LowerEnemy->HeavyDebrisLarge = 0;
		LowerEnemy->HandleHullHit(nullptr, LowerImpact, Normal, LowerEnemy->BreachSpeedSmall + 100.0f);
		LowerEnemy->HandleHullHit(nullptr, LowerImpact, Normal, LowerEnemy->BreachSpeedSmall + 100.0f);
		bOk &= TestEqual(TEXT("Non-cannon hit does not consume lower armor"),
			LowerEnemy->GetDetachedArmorPanelCount(), 0);
		bOk &= TestEqual(TEXT("Default mode does not tally compatibility compartments"),
			LowerEnemy->GetCompartmentHitCount(LowerComp), 0);
		bOk &= TestEqual(TEXT("Default mode does not release compatibility chunks"),
			LowerEnemy->GetChunkReleaseCount(), 0);
		bOk &= TestEqual(TEXT("Default mode creates no compatibility fallback debris"),
			LowerEnemy->HeavyDebris->GetActiveCount(), 0);

		LowerEnemy->HandleHullHit(LowerBallOne, LowerImpact, Normal, LowerEnemy->BreachSpeedSmall + 100.0f);
		bOk &= TestEqual(TEXT("First light cannon hit loosens lower armor"),
			LowerEnemy->GetDetachedArmorPanelCount(), 0);
		const int32 BreachesAfterFirstLowerRound = LowerEnemy->GetHullBreachCount();
		LowerEnemy->HandleHullHit(LowerBallOne, LowerImpact, Normal, LowerEnemy->BreachSpeedSmall + 100.0f);
		bOk &= TestEqual(TEXT("Reused cannonball cannot book another breach"),
			LowerEnemy->GetHullBreachCount(), BreachesAfterFirstLowerRound);
		bOk &= TestEqual(TEXT("Reused cannonball cannot finish lower armor"),
			LowerEnemy->GetDetachedArmorPanelCount(), 0);
		LowerEnemy->HandleHullHit(LowerBallTwo, LowerImpact, Normal, LowerEnemy->BreachSpeedSmall + 100.0f);
		bOk &= TestEqual(TEXT("Second light cannon hit detaches lower armor"),
			LowerEnemy->GetDetachedArmorPanelCount(), 1);

		const FVector HeavyLocal(0.0, HeavyEnemy->KeelHalfExtent.Y, -HeavyEnemy->KeelHalfExtent.Z * 0.5);
		const FVector HeavyImpact = HeavyEnemy->Body->GetCurrentFixedStepTransform().TransformPosition(HeavyLocal);
		const int32 HeavyBefore = HeavyEnemy->GetDetachedArmorPanelCount();
		HeavyEnemy->HandleHullHit(HeavyBall, HeavyImpact, Normal, HeavyEnemy->BreachSpeedLarge + 100.0f);
		bOk &= TestTrue(TEXT("Tier-three cannon hit detaches lower armor immediately"),
			HeavyEnemy->GetDetachedArmorPanelCount() > HeavyBefore);
	}
	TearDownEnemyWorld(World);
	return bOk;
}

// The real Box3D hit event reaches the enemy's modular armor once, then the
// claimed round retires outside event dispatch. Continuing the simulation cannot
// turn duplicate shape events or a ricochet into another structural impact.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonCannonArmorDispatchTest,
	"Box3D.Pharaon.CannonArmorHitDispatchConsumesRound", PharaonEnemyTestFlags)
bool FPharaonCannonArmorDispatchTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeEnemyPlayWorld(TEXT("PharaonCannonArmorDispatch"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		APharaonEnemyShip* Enemy = SpawnEnemy(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Subsystem"), Sub) || !TestNotNull(TEXT("Enemy"), Enemy))
		{
			TearDownEnemyWorld(World);
			return false;
		}
		Sub->Tick(DT);

		const FTransform Pose = Enemy->Body->GetCurrentFixedStepTransform();
		const FVector UpperLocal(0.0, Enemy->KeelHalfExtent.Y + 120.0, Enemy->KeelHalfExtent.Z * 0.5);
		APharaonCannonball* Ball = SpawnArmorRound(World, Pose.TransformPosition(UpperLocal), FVector(0.0, -1200.0, 0.0));
		if (!TestNotNull(TEXT("Dispatched cannonball"), Ball))
		{
			TearDownEnemyWorld(World);
			return false;
		}

		for (int32 Step = 0; Step < 120 && Enemy->GetHullBreachCount() == 0; ++Step)
		{
			Sub->Tick(DT);
		}
		bOk &= TestEqual(TEXT("Solver-dispatched cannonball books one breach"), Enemy->GetHullBreachCount(), 1);
		bOk &= TestEqual(TEXT("Solver-dispatched cannonball detaches one upper panel"),
			Enemy->GetDetachedArmorPanelCount(), 1);

		for (int32 Step = 0; Step < 5; ++Step)
		{
			Sub->Tick(DT);
		}
		bOk &= TestEqual(TEXT("Later hit events cannot re-book the spent round"), Enemy->GetHullBreachCount(), 1);
		bOk &= TestFalse(TEXT("Spent round retires at the hit step's post-event boundary"), IsValid(Ball));
	}
	TearDownEnemyWorld(World);
	return bOk;
}

// A structural round retires at the same fixed-step boundary whether the engine
// delivers one fixed step per frame or a hitch causes all remaining steps to run
// in one accumulator batch. It cannot survive into the next pre-step or alter the
// later contact/impulse outcome solely because frame pacing changed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonStructuralRetirementPacingTest,
	"Box3D.Pharaon.StructuralRoundRetirementIsPacingIndependent", PharaonEnemyTestFlags)
bool FPharaonStructuralRetirementPacingTest::RunTest(const FString& Parameters)
{
	const FStructuralRetirementOutcome Sequential = RunStructuralRetirementScenario(false);
	const FStructuralRetirementOutcome Batched = RunStructuralRetirementScenario(true);

	bool bOk = true;
	bOk &= TestEqual(TEXT("Sequential structural hit books one breach"), Sequential.Breaches, 1);
	bOk &= TestEqual(TEXT("Batched structural hit books one breach"), Batched.Breaches, Sequential.Breaches);
	bOk &= TestEqual(TEXT("Sequential structural hit releases one panel"), Sequential.DetachedPanels, 1);
	bOk &= TestEqual(TEXT("Batched structural hit releases the same panel count"),
		Batched.DetachedPanels, Sequential.DetachedPanels);
	bOk &= TestTrue(TEXT("Sequential round retires"), Sequential.bRoundRetired);
	bOk &= TestTrue(TEXT("Batched round retires"), Batched.bRoundRetired);
	bOk &= TestEqual(TEXT("Sequential round never enters a later fixed step"),
		Sequential.ValidRoundFollowingPreSteps, 0);
	bOk &= TestEqual(TEXT("Batched round never enters a later fixed step"),
		Batched.ValidRoundFollowingPreSteps, Sequential.ValidRoundFollowingPreSteps);
	bOk &= TestEqual(TEXT("Contact hit count is independent of fixed-step batching"),
		Batched.ContactHitEvents, Sequential.ContactHitEvents);
	bOk &= TestTrue(TEXT("Enemy impulse outcome is independent of fixed-step batching"),
		Batched.EnemyVelocity.Equals(Sequential.EnemyVelocity, 0.1));
	return bOk;
}

// Compatibility remains explicitly opt-in. Without the soft GC asset, its second
// same-compartment hit still exercises deterministic tally/release bookkeeping and
// fills the missing visual leaves through the heavy Box3D fallback pool.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonHullFractureCompatibilityTest,
	"Box3D.Pharaon.HullFractureCompatibilityOptIn", PharaonEnemyTestFlags)
bool FPharaonHullFractureCompatibilityTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeEnemyPlayWorld(TEXT("PharaonHullCompatibility"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		APharaonEnemyShip* Enemy = SpawnEnemy(World, FVector(0, 0, 60.0), 0.0f, true);
		if (!TestNotNull(TEXT("Subsystem"), Sub) || !TestNotNull(TEXT("Compatibility enemy"), Enemy))
		{
			TearDownEnemyWorld(World);
			return false;
		}
		Enemy->HeavyDebrisSmall = 0;
		Enemy->HeavyDebrisMedium = 0;
		Enemy->HeavyDebrisLarge = 0;
		for (int32 Step = 0; Step < 2; ++Step) { Sub->Tick(DT); }

		const FVector LocalImpact(0.0, Enemy->KeelHalfExtent.Y, -Enemy->KeelHalfExtent.Z * 0.5);
		const FVector WorldImpact = Enemy->Body->GetCurrentFixedStepTransform().TransformPosition(LocalImpact);
		const int32 Comp = Enemy->Flooding->GetCompartmentForLocalPoint(LocalImpact);
		Enemy->HandleHullHit(nullptr, WorldImpact, FVector(0.0, -1.0, 0.0), Enemy->BreachSpeedMedium + 100.0f);
		bOk &= TestEqual(TEXT("Compatibility first hit tallied"), Enemy->GetCompartmentHitCount(Comp), 1);
		bOk &= TestEqual(TEXT("Compatibility first hit does not release"), Enemy->GetChunkReleaseCount(), 0);
		Enemy->HandleHullHit(nullptr, WorldImpact, FVector(0.0, -1.0, 0.0), Enemy->BreachSpeedMedium + 100.0f);
		bOk &= TestEqual(TEXT("Compatibility second hit tallied"), Enemy->GetCompartmentHitCount(Comp), 2);
		bOk &= TestEqual(TEXT("Compatibility second hit releases once"), Enemy->GetChunkReleaseCount(), 1);
		bOk &= TestTrue(TEXT("Compatibility headless fallback activates heavy debris"),
			Enemy->HeavyDebris->GetActiveCount() > 0);
	}
	TearDownEnemyWorld(World);
	return bOk;
}

// A sail breaks off ONLY when a cannonball strikes the canvas directly. A hit whose
// ImpactPoint lies inside a sail's bounds detaches that sail as a live Box3D body
// pinned by a revolute joint (it swings from the yard) and books NO hull breach or
// damage — a ball through canvas does not hole the hull. A hit on the keel instead
// drives the normal hull-breach path and leaves every sail bent on.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonSailDirectHitTest, "Box3D.Pharaon.SailDetachesOnlyOnDirectHit", PharaonEnemyTestFlags)
bool FPharaonSailDirectHitTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeEnemyPlayWorld(TEXT("PharaonSailDetach"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownEnemyWorld(World); return false; }

		// A plain player-class galleon (sails are a base-class feature).
		APharaonShipPawn* Ship = SpawnGunner(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship) || !TestNotNull(TEXT("Mainsail mesh"), Ship->MainSailMesh.Get()))
		{
			TearDownEnemyWorld(World);
			return false;
		}
		Ship->SetSailSetting(0.0f);
		for (int32 i = 0; i < 120; ++i) { Ship->UpdateSail(DT); Sub->Tick(DT); }

		const int32 BreachesBefore = Ship->GetHullBreachCount();
		const float DamageBefore = Ship->GetHullDamage();
		// A fast round would be a LARGE hull breach anywhere on the hull — proving the
		// sail path is chosen by LOCATION, not by being a weak hit.
		const float FastSpeed = Ship->BreachSpeedLarge + 1000.0f;
		const FVector Normal(0.0, -1.0, 0.0);

		// (a) A ball THROUGH THE MAINSAIL (its cloth centre): detach onto a pivot, no breach.
		const FVector SailWorld = Ship->MainSailMesh->GetComponentLocation();
		Ship->HandleHullHit(nullptr, SailWorld, Normal, FastSpeed);

		bOk &= TestTrue(TEXT("Mainsail detached on a direct hit"), Ship->IsSailDetached(1));
		ABox3DBodyActor* SailActor = Ship->GetDetachedSailActor(1);
		bOk &= TestNotNull(TEXT("Sail body actor spawned"), SailActor);
		bOk &= TestEqual(TEXT("Sail hit books NO hull breach"), Ship->GetHullBreachCount(), BreachesBefore);
		bOk &= TestEqual(TEXT("Sail hit books NO hull damage"), Ship->GetHullDamage(), DamageBefore);

		// The sail is pinned by a revolute joint (lazy-formed once both bodies valid).
		Sub->Tick(DT);
		UBox3DRevoluteJointComponent* Joint =
			SailActor ? SailActor->FindComponentByClass<UBox3DRevoluteJointComponent>() : nullptr;
		bOk &= TestNotNull(TEXT("Sail pinned by a revolute joint"), Joint);
		if (Joint)
		{
			bOk &= TestTrue(TEXT("Sail joint is live"), Joint->HasValidJoint());
		}

		// (b) A hit on the KEEL (well below deck) drives the HULL path; sails stay
		// bent on. Use a TIER-2 speed: a tier-3 keel hit deliberately snaps the
		// next mast (brief GCFRACTURE), and a snapped mast now takes its own sail
		// with it (review fix on b35ced2) — that mast-carried removal is correct
		// and NOT the direct-hit detach this test isolates.
		const FVector KeelWorld = Ship->GetActorTransform().TransformPosition(FVector(0.0, 400.0, -200.0));
		const float MediumSpeed = Ship->BreachSpeedMedium + 200.0f; // tier 2: breaches, no mast snap
		Ship->HandleHullHit(nullptr, KeelWorld, Normal, MediumSpeed);
		bOk &= TestTrue(TEXT("Keel hit punches a hull breach"), Ship->GetHullBreachCount() > BreachesBefore);
		bOk &= TestFalse(TEXT("Foresail still bent on after a hull hit"), Ship->IsSailDetached(0));
		bOk &= TestFalse(TEXT("Mizzensail still bent on after a hull hit"), Ship->IsSailDetached(2));

		// (c) A TIER-3 keel hit snaps the next intact mast — and the mast takes its
		// sail with it (the sail is hidden with the mast and marked detached so its
		// invisible hit proxy cannot "detach" later out of thin air).
		Ship->HandleHullHit(nullptr, KeelWorld, Normal, FastSpeed);
		bOk &= TestTrue(TEXT("Tier-3 keel hit snapped the fore mast"), Ship->IsPartFractured(0));
		bOk &= TestTrue(TEXT("Snapped fore mast took its foresail with it"), Ship->IsSailDetached(0));
	}
	TearDownEnemyWorld(World);
	return bOk;
}

// The ship's WHEEL sheds ONLY on a direct hit, never from plain hull damage. A hull
// hit that does NOT land on the wheel (a keel breach) leaves the wheel bolted on; a
// hit whose impact point lands ON the wheel detaches it as a live Box3D body pinned by
// a revolute joint (it dangles on the deck edge) and books NO hull breach or damage —
// the same contract as a direct sail strike. Mirrors SailDetachesOnlyOnDirectHit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonWheelDirectHitTest, "Box3D.Pharaon.WheelDetachesOnlyOnDirectHit", PharaonEnemyTestFlags)
bool FPharaonWheelDirectHitTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeEnemyPlayWorld(TEXT("PharaonWheelDetach"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownEnemyWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnGunner(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship) || !TestNotNull(TEXT("Wheel mesh"), Ship->WheelMesh.Get()))
		{
			TearDownEnemyWorld(World);
			return false;
		}
		Ship->SetSailSetting(0.0f);
		for (int32 i = 0; i < 120; ++i) { Ship->UpdateSail(DT); Sub->Tick(DT); }

		bOk &= TestFalse(TEXT("Wheel bolted on at rest"), Ship->IsPartFractured(3));

		// (a) A TIER-2 keel hit (a breach, no mast snap) well away from the wheel: the
		// wheel is OFF the damage ladder, so it stays put while the hull holes.
		const int32 BreachesBefore = Ship->GetHullBreachCount();
		const FVector Normal(0.0, -1.0, 0.0);
		const FVector KeelWorld = Ship->GetActorTransform().TransformPosition(FVector(0.0, 400.0, -200.0));
		const float MediumSpeed = Ship->BreachSpeedMedium + 200.0f;
		Ship->HandleHullHit(nullptr, KeelWorld, Normal, MediumSpeed);
		bOk &= TestTrue(TEXT("Keel hit punches a hull breach"), Ship->GetHullBreachCount() > BreachesBefore);
		bOk &= TestFalse(TEXT("Wheel still bolted on after a plain hull hit"), Ship->IsPartFractured(3));

		// (b) A DIRECT hit on the wheel (its own world location): detach it onto a hinge,
		// book NOTHING on the hull.
		const int32 BreachesBefore2 = Ship->GetHullBreachCount();
		const float DamageBefore = Ship->GetHullDamage();
		const FVector WheelWorld = Ship->WheelMesh->GetComponentLocation();
		Ship->HandleHullHit(nullptr, WheelWorld, Normal, MediumSpeed);

		bOk &= TestTrue(TEXT("Wheel detached on a direct hit"), Ship->IsPartFractured(3));
		ABox3DBodyActor* WheelActor = Ship->GetFracturedPartActor(3);
		bOk &= TestNotNull(TEXT("Wheel body actor spawned"), WheelActor);
		bOk &= TestEqual(TEXT("Wheel hit books NO hull breach"), Ship->GetHullBreachCount(), BreachesBefore2);
		bOk &= TestEqual(TEXT("Wheel hit books NO hull damage"), Ship->GetHullDamage(), DamageBefore);

		// The wheel is pinned by a revolute joint (lazy-formed once both bodies valid).
		Sub->Tick(DT);
		UBox3DRevoluteJointComponent* Joint =
			WheelActor ? WheelActor->FindComponentByClass<UBox3DRevoluteJointComponent>() : nullptr;
		bOk &= TestNotNull(TEXT("Wheel pinned by a revolute joint"), Joint);
		if (Joint)
		{
			bOk &= TestTrue(TEXT("Wheel joint is live"), Joint->HasValidJoint());
		}
	}
	TearDownEnemyWorld(World);
	return bOk;
}

// A ship that founders pays out ammo: when her flooding crosses into the sinking
// state she ejects a deterministic ring of salvage casks (exactly SinkingSalvageCasks)
// for the player to sail through and rearm — once, even if the state re-broadcasts.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonSinkingPaysSalvageTest, "Box3D.Pharaon.SinkingShipPaysSalvage", PharaonEnemyTestFlags)
bool FPharaonSinkingPaysSalvageTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeEnemyPlayWorld(TEXT("PharaonSinkSalvage"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownEnemyWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnGunner(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship) || !TestNotNull(TEXT("Flooding"), Ship->Flooding.Get()))
		{
			TearDownEnemyWorld(World);
			return false;
		}
		Ship->SetSailSetting(0.0f);
		for (int32 i = 0; i < 60; ++i) { Ship->UpdateSail(DT); Sub->Tick(DT); }

		int32 CasksBefore = 0;
		for (TActorIterator<APharaonSalvage> It(World); It; ++It) { ++CasksBefore; }
		bOk &= TestEqual(TEXT("No salvage before she sinks"), CasksBefore, 0);

		// Cross into the sinking state (the flooding component's own signal). BeginPlay
		// bound the ship's payout to it — deterministic ring, no RNG.
		Ship->Flooding->OnSinkingStateChanged.Broadcast(true);

		int32 Casks = 0;
		for (TActorIterator<APharaonSalvage> It(World); It; ++It) { ++Casks; }
		bOk &= TestEqual(TEXT("Sinking ship pays out the cask ring"), Casks, 3); // SinkingSalvageCasks

		// One-shot: a re-broadcast does not double-pay.
		Ship->Flooding->OnSinkingStateChanged.Broadcast(true);
		int32 CasksAfter = 0;
		for (TActorIterator<APharaonSalvage> It(World); It; ++It) { ++CasksAfter; }
		bOk &= TestEqual(TEXT("Sinking payout is one-shot"), CasksAfter, Casks);
	}
	TearDownEnemyWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
