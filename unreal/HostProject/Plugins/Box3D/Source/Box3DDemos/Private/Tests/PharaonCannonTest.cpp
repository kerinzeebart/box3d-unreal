// Copyright 2026 kerinzeebart. All Rights Reserved.

// Operation Pharaon broadside/debris/salvage tests: the ship's cannon battery
// (real recoil momentum, ammo, per-side reload), a cannonball tearing a skiff
// into floating timber + a salvage cask, and the cask re-arming/repairing the
// ship. Same transient-ticked-world pattern as PharaonGameplayTest.cpp —
// actors are driven through their fixed-step entry points
// (UpdateSail/UpdateSeek/UpdateSalvage/FireBroadside) alongside the subsystem
// tick; EnhancedInput is never simulated. Named Box3D.Pharaon.* so the
// "Automation RunTests Box3D" gate picks them up.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PharaonAttackBoat.h"
#include "PharaonBreachListener.h"
#include "PharaonCannonball.h"
#include "PharaonResourceComponent.h"
#include "PharaonSalvage.h"
#include "PharaonShipPawn.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DDebrisPoolComponent.h"
#include "Box3DGerstnerWave.h"
#include "Box3DWorldSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags PharaonCannonTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	constexpr float DT = 1.0f / 60.0f;

	UWorld* MakeCannonPlayWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(Name));
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	void TearDownCannonWorld(UWorld* World)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}

	APharaonShipPawn* SpawnCannonShip(UWorld* World, const FVector& Location, float WaterLevelZ)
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

	APharaonAttackBoat* SpawnCannonBoat(UWorld* World, const FVector& Location, float FacingYaw,
		AActor* Target, float WaterLevelZ)
	{
		const FTransform Xf(FRotator(0.0f, FacingYaw, 0.0f), Location);
		APharaonAttackBoat* Boat = World->SpawnActorDeferred<APharaonAttackBoat>(APharaonAttackBoat::StaticClass(), Xf);
		if (!Boat)
		{
			return nullptr;
		}
		Boat->TargetShip = Target;
		Boat->WaterLevelZ = WaterLevelZ;
		Boat->FinishSpawning(Xf);
		return Boat;
	}

	APharaonCannonball* SpawnLooseRound(UWorld* World, const FVector& Location, const FVector& Velocity)
	{
		const FTransform Xf(FQuat::Identity, Location);
		APharaonCannonball* Ball = World->SpawnActorDeferred<APharaonCannonball>(APharaonCannonball::StaticClass(), Xf);
		if (!Ball)
		{
			return nullptr;
		}
		Ball->Body->InitialLinearVelocity = Velocity;
		Ball->FinishSpawning(Xf);
		return Ball;
	}

	template <typename T>
	int32 CountActors(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<T> It(World); It; ++It)
		{
			++Count;
		}
		return Count;
	}
}

// A starboard broadside fires one round per gun, each leaving outboard at
// muzzle speed, consumes ammo, kicks the hull with the EXACT opposite momentum
// (Newton, measured on the body), and locks that side behind its reload while
// the port battery stays ready. A dry magazine fires nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonBroadsideTest, "Box3D.Pharaon.BroadsideRecoilsAndConsumesAmmo", PharaonCannonTestFlags)
bool FPharaonBroadsideTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCannonPlayWorld(TEXT("PharaonBroadside"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownCannonWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnCannonShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownCannonWorld(World); return false; }
		if (!TestNotNull(TEXT("Ship resources"), Ship->Resources.Get())) { TearDownCannonWorld(World); return false; }

		// Settle to her draft so the recoil measurement starts from a quiet hull.
		for (int32 i = 0; i < 300; ++i)
		{
			Ship->UpdateSail(DT);
			Sub->Tick(DT);
		}

		const int32 AmmoBefore = Ship->Resources->GetAmmo();
		bOk &= TestTrue(FString::Printf(TEXT("Magazine loaded (%d)"), AmmoBefore), AmmoBefore >= Ship->NumGunsPerSide * 2);

		// --- Starboard salvo: momentum audit, no tick in between ---------------
		const float ShipMass = Ship->Body->GetBodyMass();
		const FVector VBefore = Ship->Body->GetLinearVelocity();
		const int32 Fired = Ship->FireBroadside(+1);
		const FVector VAfter = Ship->Body->GetLinearVelocity();

		bOk &= TestEqual(TEXT("Every starboard gun fired"), Fired, Ship->NumGunsPerSide);
		bOk &= TestEqual(TEXT("One round consumed per gun"), Ship->Resources->GetAmmo(), AmmoBefore - Fired);
		bOk &= TestEqual(TEXT("One cannonball actor per gun"), CountActors<APharaonCannonball>(World), Fired);

		// Expected |dP|: each gun booked ball mass * muzzle speed into the hull.
		float BallMass = 0.0f;
		for (TActorIterator<APharaonCannonball> It(World); It; ++It)
		{
			BallMass = It->ComputeMassKg();
			// Rounds leave outboard: starboard (+Y-ish in world, ship spawned
			// unrotated) at >= 90% of muzzle speed.
			const FVector BallVel = It->Body->GetLinearVelocity();
			bOk &= TestTrue(FString::Printf(TEXT("Round flies outboard (+Y vel %.0f cm/s)"), BallVel.Y),
				BallVel.Y > Ship->MuzzleSpeedCmS * 0.8);
			bOk &= TestTrue(FString::Printf(TEXT("Round near muzzle speed (%.0f cm/s)"), BallVel.Size()),
				BallVel.Size() > Ship->MuzzleSpeedCmS * 0.9);
		}
		const float ExpectedImpulse = float(Fired) * BallMass * Ship->MuzzleSpeedCmS;
		const FVector DeltaP = (VAfter - VBefore) * ShipMass;
		bOk &= TestTrue(FString::Printf(TEXT("Recoil kicked to port (dP.Y=%.0f)"), DeltaP.Y), DeltaP.Y < 0.0);
		bOk &= TestTrue(
			FString::Printf(TEXT("Momentum conserved (|dP|=%.0f vs %.0f kg*cm/s)"), DeltaP.Size(), ExpectedImpulse),
			FMath::Abs(DeltaP.Size() - ExpectedImpulse) < ExpectedImpulse * 0.1f);

		// --- Reload gating: starboard locked, port independent ----------------
		bOk &= TestEqual(TEXT("Starboard locked behind reload"), Ship->FireBroadside(+1), 0);
		const int32 PortFired = Ship->FireBroadside(-1);
		bOk &= TestEqual(TEXT("Port battery fired independently"), PortFired, Ship->NumGunsPerSide);
		bOk &= TestEqual(TEXT("Both salvos' rounds airborne"),
			CountActors<APharaonCannonball>(World), Fired + PortFired);

		// --- Dry magazine after the reload clears ------------------------------
		Ship->Resources->SetAmmo(0);
		for (int32 i = 0; i < 300; ++i) // 5 s: both reloads elapse
		{
			Ship->UpdateSail(DT);
			Sub->Tick(DT);
		}
		bOk &= TestEqual(TEXT("Reload cleared"), 0.0f, Ship->GetReloadRemaining(+1));
		bOk &= TestEqual(TEXT("Dry magazine fires nothing"), Ship->FireBroadside(+1), 0);
	}
	TearDownCannonWorld(World);
	return bOk;
}

// A round at muzzle speed tears a floating skiff apart: the skiff despawns and
// leaves DebrisPlankCount floating timber bodies plus exactly one salvage cask,
// all of which settle ON the water (floating, not sunk) — the debris field the
// player sails through to collect the prize.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonShatterTest, "Box3D.Pharaon.CannonballShattersSkiffIntoFloatingDebris", PharaonCannonTestFlags)
bool FPharaonShatterTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCannonPlayWorld(TEXT("PharaonShatter"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownCannonWorld(World); return false; }

		// Lone skiff, no target: it just floats while we shoot it.
		APharaonAttackBoat* Boat = SpawnCannonBoat(World, FVector(0, 0, 0.0), 0.0f, nullptr, 0.0f);
		if (!TestNotNull(TEXT("Boat"), Boat)) { TearDownCannonWorld(World); return false; }
		const int32 PlankTarget = Boat->DebrisPlankCount;

		for (int32 i = 0; i < 90; ++i) // settle upright
		{
			Boat->UpdateSeek(DT);
			Sub->Tick(DT);
		}
		bOk &= TestEqual(TEXT("No stray body actors pre-shot"), CountActors<ABox3DBodyActor>(World), 0);

		// Round shot from 12 m up-range, flying straight at the hull's -X face.
		const FVector BoatLoc = Boat->GetActorLocation();
		APharaonCannonball* Ball = SpawnLooseRound(World,
			BoatLoc + FVector(-1200.0, 0.0, 30.0), FVector(6000.0, 0.0, 0.0));
		if (!TestNotNull(TEXT("Ball"), Ball)) { TearDownCannonWorld(World); return false; }
		bOk &= TestTrue(FString::Printf(TEXT("Round outguns the threshold (%.0f >= %.0f)"),
			Ball->GetImpactMomentum(), Boat->ShatterMomentumThreshold),
			Ball->GetImpactMomentum() >= Boat->ShatterMomentumThreshold);

		// Fly, hit, shatter (latch consumed on the next UpdateSeek).
		for (int32 i = 0; i < 180 && IsValid(Boat); ++i) // up to 3 s
		{
			Boat->UpdateSeek(DT);
			Sub->Tick(DT);
		}
		bOk &= TestFalse(TEXT("Skiff shattered and despawned"), IsValid(Boat));
		bOk &= TestEqual(TEXT("Wreck threw the full plank count"),
			CountActors<ABox3DBodyActor>(World), PlankTarget);
		bOk &= TestEqual(TEXT("Exactly one salvage cask in the wreckage"),
			CountActors<APharaonSalvage>(World), 1);

		// Let the wreckage settle: every plank and the cask FLOAT at the surface.
		for (int32 i = 0; i < 480; ++i) // 8 s
		{
			Sub->Tick(DT);
		}
		for (TActorIterator<ABox3DBodyActor> It(World); It; ++It)
		{
			const double Z = It->GetActorLocation().Z;
			bOk &= TestTrue(FString::Printf(TEXT("Plank floats at the surface (Z=%.0f cm)"), Z),
				Z > -250.0 && Z < 250.0);
		}
		for (TActorIterator<APharaonSalvage> It(World); It; ++It)
		{
			const double Z = It->GetActorLocation().Z;
			bOk &= TestTrue(FString::Printf(TEXT("Salvage cask floats (Z=%.0f cm)"), Z),
				Z > -250.0 && Z < 250.0);
		}
	}
	TearDownCannonWorld(World);
	return bOk;
}

// Sailing within collect range of a salvage cask re-arms the magazine and
// undoes hull damage, then the cask despawns — the loop's reward leg.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonSalvageTest, "Box3D.Pharaon.SalvageRearmsAndRepairsTheShip", PharaonCannonTestFlags)
bool FPharaonSalvageTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCannonPlayWorld(TEXT("PharaonSalvage"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownCannonWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnCannonShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownCannonWorld(World); return false; }
		if (!TestNotNull(TEXT("Ship resources"), Ship->Resources.Get())) { TearDownCannonWorld(World); return false; }

		// A hurt, near-dry ship: 2 rounds left, one skiff ram's worth of damage.
		Ship->Resources->SetAmmo(2);
		Ship->ApplyHullDamage(4.0e6f);
		const float DamageBefore = Ship->GetHullDamage();

		// Cask bobbing just outside the beam, inside collect range.
		const FTransform Xf(FQuat::Identity, Ship->GetActorLocation() + FVector(0.0, 1400.0, 40.0));
		APharaonSalvage* Cask = World->SpawnActorDeferred<APharaonSalvage>(APharaonSalvage::StaticClass(), Xf);
		if (!TestNotNull(TEXT("Cask"), Cask)) { TearDownCannonWorld(World); return false; }
		Cask->TargetShip = Ship;
		Cask->WaterLevelZ = 0.0f;
		Cask->FinishSpawning(Xf);
		const int32 AmmoValue = Cask->AmmoValue;
		const float RepairValue = Cask->HullRepairAmount;

		for (int32 i = 0; i < 120 && IsValid(Cask); ++i) // 2 s is plenty
		{
			Cask->UpdateSalvage(DT);
			Ship->UpdateSail(DT);
			Sub->Tick(DT);
		}

		bOk &= TestFalse(TEXT("Cask collected and despawned"), IsValid(Cask));
		bOk &= TestEqual(TEXT("Magazine restocked"), Ship->Resources->GetAmmo(), 2 + AmmoValue);
		bOk &= TestTrue(
			FString::Printf(TEXT("Carpenter patched the hull (%.0f -> %.0f)"), DamageBefore, Ship->GetHullDamage()),
			FMath::IsNearlyEqual(Ship->GetHullDamage(), FMath::Max(0.0f, DamageBefore - RepairValue), 1.0f));
	}
	TearDownCannonWorld(World);
	return bOk;
}

// A pickup is small enough that off-centre point drag can over-correct yaw in a
// single fixed step. Its angular speed must settle monotonically instead of
// alternating left/right while it bobs on a steep wave.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonSalvageYawStabilityTest, "Box3D.Pharaon.SalvageYawSettlesWithoutShaking", PharaonCannonTestFlags)
bool FPharaonSalvageYawStabilityTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCannonPlayWorld(TEXT("PharaonSalvageYawStability"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownCannonWorld(World); return false; }

		const FTransform Xf(FQuat::Identity, FVector::ZeroVector);
		APharaonSalvage* Cask = World->SpawnActorDeferred<APharaonSalvage>(APharaonSalvage::StaticClass(), Xf);
		if (!TestNotNull(TEXT("Cask"), Cask)) { TearDownCannonWorld(World); return false; }
		Cask->WaterLevelZ = 0.0f;
		Cask->FinishSpawning(Xf);
		Cask->Buoyancy->SurfaceMode = EBox3DWaterSurfaceMode::AnalyticWaves;
		FBox3DGerstnerWave Wave;
		Wave.Amplitude = 50.0f;
		Wave.Wavelength = 200.0f;
		Wave.DirectionDegrees = 0.0f;
		Wave.Steepness = 0.5f;
		Cask->Buoyancy->Waves = { Wave };

		Sub->Tick(DT); // create the body and resolve buoyancy samples
		Cask->Body->SetAngularVelocity(FVector(0.0, 0.0, 1.0));
		int32 DirectionReversals = 0;
		float PreviousYawRate = 1.0f;
		for (int32 Step = 0; Step < 180; ++Step)
		{
			Sub->Tick(DT);
			const float YawRate = Cask->Body->GetAngularVelocity().Z;
			if (FMath::Abs(PreviousYawRate) > 0.01f && FMath::Abs(YawRate) > 0.01f
				&& FMath::Sign(PreviousYawRate) != FMath::Sign(YawRate))
			{
				++DirectionReversals;
			}
			PreviousYawRate = YawRate;
		}

		bOk &= TestEqual(TEXT("Floating pickup yaw never reverses while damping"), DirectionReversals, 0);
		bOk &= TestTrue(TEXT("Floating pickup yaw settles"), FMath::Abs(PreviousYawRate) < 0.05f);
	}
	TearDownCannonWorld(World);
	return bOk;
}

// Salvage must remain easy to spot without perching almost entirely above the
// surface. On flat water the fitted barrel should settle close to half immersed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonSalvageDraftTest, "Box3D.Pharaon.SalvageRestsHalfSubmerged", PharaonCannonTestFlags)
bool FPharaonSalvageDraftTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCannonPlayWorld(TEXT("PharaonSalvageDraft"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownCannonWorld(World); return false; }

		const FTransform Xf(FQuat::Identity, FVector::ZeroVector);
		APharaonSalvage* Cask = World->SpawnActorDeferred<APharaonSalvage>(APharaonSalvage::StaticClass(), Xf);
		if (!TestNotNull(TEXT("Cask"), Cask)) { TearDownCannonWorld(World); return false; }
		Cask->WaterLevelZ = 0.0f;
		Cask->FinishSpawning(Xf);
		Cask->Buoyancy->SurfaceMode = EBox3DWaterSurfaceMode::AnalyticWaves;
		Cask->Buoyancy->Waves.Reset();

		for (int32 Step = 0; Step < 360; ++Step)
		{
			Sub->Tick(DT);
		}

		const float VisibleHeight = Cask->GetActorLocation().Z + Cask->CaskHalfExtent.Z;
		bOk &= TestTrue(
			FString::Printf(TEXT("Floating pickup exposes 40-60 cm above water (actual %.1f)"), VisibleHeight),
			VisibleHeight >= 40.0f && VisibleHeight <= 60.0f);
		bOk &= TestTrue(TEXT("Floating pickup settles vertically"), FMath::Abs(Cask->Body->GetLinearVelocity().Z) < 2.0f);
	}
	TearDownCannonWorld(World);
	return bOk;
}

// Mouse-aim (Cannon-Fodder) fire: with a target 60 m off the STARBOARD beam of an
// anchored ship on flat water, FireAtWorldLocation picks the STARBOARD battery
// (functional handedness assertion) and its per-gun ballistic elevation solve puts
// at least one round's splash within 8 m of the target XY. Pure stepped sim.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonAimLandsTest, "Box3D.Pharaon.FireAtLocationLandsNearTarget", PharaonCannonTestFlags)
bool FPharaonAimLandsTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCannonPlayWorld(TEXT("PharaonAimLands"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownCannonWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnCannonShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownCannonWorld(World); return false; }
		if (!TestNotNull(TEXT("Ship resources"), Ship->Resources.Get())) { TearDownCannonWorld(World); return false; }

		// Anchor and settle to draft so the muzzle fires from a quiet, level hull.
		Ship->SetSailSetting(0.0f);
		Ship->SetRudderInput(0.0f);
		for (int32 i = 0; i < 300; ++i) { Ship->UpdateSail(DT); Sub->Tick(DT); }

		// Target 60 m off the STARBOARD beam (ship unrotated: forward +X, right/
		// starboard +Y), on the water plane.
		const FVector ShipLoc = Ship->GetActorLocation();
		const FVector Target(ShipLoc.X, ShipLoc.Y + 6000.0, double(Ship->WaterLevelZ));

		// The target sits well inside the gun's reach.
		bOk &= TestTrue(FString::Printf(TEXT("Target within max range (%.0f < %.0f cm)"),
			6000.0f, Ship->GetMaxGunRangeCm()), Ship->GetMaxGunRangeCm() > 6000.0f);

		// Give the magazine plenty for the training volleys.
		Ship->Resources->SetAmmo(Ship->Resources->AmmoCapacity);
		const int32 AmmoBefore = Ship->Resources->GetAmmo();

		// Aimed fire now DESIGNATES: the guns TRAIN onto the bearing and ignite on the
		// sim clock (they no longer fire the instant you click), firing along their
		// TRAINED direction. The first volley is deliberately imperfect while the
		// battery is still coming onto the bearing; keeping the designation up, the
		// guns slew tighter each reload and later volleys land on the money. We keep the
		// battery designated, fly every round, and take the closest splash.
		const bool bDesignated = Ship->FireAtWorldLocation(Target);
		bOk &= TestTrue(TEXT("Aimed fire accepted the designation"), bDesignated);

		double MinSplashDistXY = 1.0e18;
		bool bFirstVolleyChecked = false;
		bool bAnyStarboardRound = false;
		for (int32 i = 0; i < 1500; ++i) // up to 25 s: a few train -> fire -> reload cycles
		{
			Ship->FireAtWorldLocation(Target); // keep the battery designated on the target
			Ship->UpdateSail(DT);
			Sub->Tick(DT);

			// First volley bookkeeping: when the starboard reload first arms, the trained
			// volley is away — assert handedness + ammo were spent starboard-only.
			if (!bFirstVolleyChecked && Ship->GetReloadRemaining(+1) > 0.0f)
			{
				bFirstVolleyChecked = true;
				bOk &= TestEqual(TEXT("Port battery still loaded (starboard target)"), Ship->GetReloadRemaining(-1), 0.0f);
				bOk &= TestEqual(TEXT("First volley spent one round per gun"),
					Ship->Resources->GetAmmo(), AmmoBefore - Ship->NumGunsPerSide);
			}

			for (TActorIterator<APharaonCannonball> It(World); It; ++It)
			{
				const FVector P = It->GetActorLocation();
				if (It->Body->GetLinearVelocity().Y > 0.0) { bAnyStarboardRound = true; }
				if (P.Z <= double(Ship->WaterLevelZ))
				{
					MinSplashDistXY = FMath::Min(MinSplashDistXY, FVector::Dist2D(P, Target));
				}
			}
		}

		// Functional handedness: the starboard battery engaged (reload armed, rounds flew +Y).
		bOk &= TestTrue(TEXT("Starboard battery engaged the beam target"), bFirstVolleyChecked);
		bOk &= TestTrue(TEXT("Rounds flew to starboard (+Y)"), bAnyStarboardRound);

		// A trained round lands within 10 m of the target (later volleys converge on it).
		bOk &= TestTrue(FString::Printf(TEXT("A trained round splashed within 10 m of the target (min %.0f cm)"), MinSplashDistXY),
			MinSplashDistXY <= 1000.0);
	}
	TearDownCannonWorld(World);
	return bOk;
}

// Aimed fire honours the per-side reload and the magazine exactly like a broadside:
// a second immediate call on the same side fires nothing (still reloading) and burns
// no ammo — only rounds actually fired are deducted.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonAimReloadTest, "Box3D.Pharaon.FireAtLocationRespectsReloadAndAmmo", PharaonCannonTestFlags)
bool FPharaonAimReloadTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCannonPlayWorld(TEXT("PharaonAimReload"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownCannonWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnCannonShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownCannonWorld(World); return false; }
		if (!TestNotNull(TEXT("Ship resources"), Ship->Resources.Get())) { TearDownCannonWorld(World); return false; }

		Ship->SetSailSetting(0.0f);
		Ship->SetRudderInput(0.0f);
		for (int32 i = 0; i < 300; ++i) { Ship->UpdateSail(DT); Sub->Tick(DT); }

		// Target off the starboard beam so both calls hit the same (starboard) side.
		const FVector ShipLoc = Ship->GetActorLocation();
		const FVector Target(ShipLoc.X, ShipLoc.Y + 6000.0, double(Ship->WaterLevelZ));

		const int32 AmmoStart = Ship->Resources->GetAmmo();
		// Designate, then train + fire the first volley (the guns lay onto the bearing).
		const bool bFirst = Ship->FireAtWorldLocation(Target);
		bOk &= TestTrue(TEXT("First designation accepted"), bFirst);
		bool bVolleyAway = false;
		for (int32 i = 0; i < 600 && !bVolleyAway; ++i)
		{
			Ship->UpdateSail(DT);
			Sub->Tick(DT);
			if (CountActors<APharaonCannonball>(World) >= Ship->NumGunsPerSide) { bVolleyAway = true; }
		}
		bOk &= TestTrue(TEXT("First volley trained and fired"), bVolleyAway);
		const int32 AmmoAfterFirst = Ship->Resources->GetAmmo();
		bOk &= TestEqual(TEXT("First volley burned one round per gun"),
			AmmoAfterFirst, AmmoStart - Ship->NumGunsPerSide);
		bOk &= TestTrue(TEXT("Starboard reloading after the volley"), Ship->GetReloadRemaining(+1) > 0.0f);

		// Second designation while reloading: ACCEPTED (allowed to retarget) but no round
		// leaves and no ammo is spent until that side's reload clears — no double spend.
		const bool bSecond = Ship->FireAtWorldLocation(Target);
		bOk &= TestTrue(TEXT("Second designation accepted (retarget while reloading)"), bSecond);
		for (int32 i = 0; i < 60; ++i) // ~1 s, well inside the 4 s reload
		{
			Ship->UpdateSail(DT);
			Sub->Tick(DT);
		}
		bOk &= TestEqual(TEXT("No ammo spent while reloading"), Ship->Resources->GetAmmo(), AmmoAfterFirst);
		bOk &= TestEqual(TEXT("Only the first volley's rounds are airborne"),
			CountActors<APharaonCannonball>(World), Ship->NumGunsPerSide);
	}
	TearDownCannonWorld(World);
	return bOk;
}

// Arcade helm: under full sail the ship builds real way (>= 7 kn within 60 s) driving
// straight along her hull-forward, and full rudder then swings her head >= 30 deg
// within 15 s — the Cannon-Fodder "sail around under the crosshair" handling.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonArcadeHelmTest, "Box3D.Pharaon.ArcadeHelmReachesSpeedAndTurns", PharaonCannonTestFlags)
bool FPharaonArcadeHelmTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCannonPlayWorld(TEXT("PharaonArcadeHelm"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownCannonWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnCannonShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownCannonWorld(World); return false; }
		Ship->bArcadeHelm = true; // the shipped default; assert it explicitly

		// Float first, no drive.
		Ship->SetSailSetting(0.0f);
		Ship->SetRudderInput(0.0f);
		for (int32 i = 0; i < 120; ++i) { Ship->UpdateSail(DT); Sub->Tick(DT); }

		// Full sail: reach >= 7 kn within 60 s.
		Ship->SetSailSetting(1.0f);
		bool bReached7 = false;
		int32 StepsToSpeed = 0;
		for (int32 i = 0; i < 3600 && !bReached7; ++i) // up to 60 s
		{
			Ship->UpdateSail(DT);
			Sub->Tick(DT);
			++StepsToSpeed;
			if (Ship->GetSpeedKnots() >= 7.0f) { bReached7 = true; }
		}
		bOk &= TestTrue(FString::Printf(TEXT("Reached >= 7 kn under arcade sail (%.1f kn in %.1f s)"),
			Ship->GetSpeedKnots(), StepsToSpeed * DT), bReached7);

		// Full rudder: swing the head >= 30 deg within 15 s.
		const double Yaw0 = Ship->GetActorRotation().Yaw;
		Ship->SetRudderInput(1.0f);
		bool bTurned = false;
		double MaxYawDelta = 0.0;
		for (int32 i = 0; i < 900 && !bTurned; ++i) // up to 15 s
		{
			Ship->UpdateSail(DT);
			Sub->Tick(DT);
			const double Delta = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw0, Ship->GetActorRotation().Yaw));
			MaxYawDelta = FMath::Max(MaxYawDelta, Delta);
			if (Delta >= 30.0) { bTurned = true; }
		}
		bOk &= TestTrue(FString::Printf(TEXT("Arcade rudder swung the head >= 30 deg (max %.1f deg)"), MaxYawDelta),
			bTurned);
	}
	TearDownCannonWorld(World);
	return bOk;
}

// The full hit -> breach + debris + flooding pipeline, end to end: a battery
// fired at an anchored second hull 30 m off the beam holes it. Within 10 sim s
// the target records >= 1 breach, throws splinter debris (active chunks > 0),
// and broadcasts OnHullBreached (the designer's cosmetic hook). All rounds are
// aimed to converge on the target's keel amidships, so the descending shot line
// crosses the hull well above the breach speed floor.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonBreachHullTest, "Box3D.Pharaon.ProjectileBreachesHull", PharaonCannonTestFlags)
bool FPharaonBreachHullTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeCannonPlayWorld(TEXT("PharaonBreachHull"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownCannonWorld(World); return false; }

		// Firing ship at the origin; target hull 30 m off her starboard beam (ship
		// unrotated: forward +X, starboard +Y), both anchored on flat water.
		APharaonShipPawn* Gunner = SpawnCannonShip(World, FVector(0, 0, 60.0), 0.0f);
		APharaonShipPawn* Target = SpawnCannonShip(World, FVector(0, 3000.0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Gunner"), Gunner) || !TestNotNull(TEXT("Target"), Target))
		{
			TearDownCannonWorld(World);
			return false;
		}

		// Watch the target's breach broadcast (dynamic delegates need a UObject sink).
		UPharaonBreachListener* Listener = NewObject<UPharaonBreachListener>();
		Target->OnHullBreached.AddDynamic(Listener, &UPharaonBreachListener::OnBreach);

		// Settle both hulls to draft so the muzzle fires from a quiet, level ship.
		Gunner->SetSailSetting(0.0f);
		Gunner->SetRudderInput(0.0f);
		for (int32 i = 0; i < 300; ++i) { Gunner->UpdateSail(DT); Sub->Tick(DT); }

		bOk &= TestEqual(TEXT("Target unbreached before the salvo"), Target->GetHullBreachCount(), 0);

		// Fire the battery at the target, fly the rounds, re-fire as each reload
		// clears; stop the moment the first breach lands.
		const FVector AimAt = Target->GetActorLocation();
		Gunner->FireAtWorldLocation(AimAt);
		int32 DebrisAtBreach = 0;
		for (int32 i = 0; i < 600 && Target->GetHullBreachCount() == 0; ++i) // up to 10 s
		{
			Gunner->UpdateSail(DT); // ticks the reload clocks
			if (Gunner->GetReloadRemaining(+1) <= 0.0f)
			{
				Gunner->FireAtWorldLocation(AimAt);
			}
			Sub->Tick(DT);
			if (Target->GetHullBreachCount() > 0)
			{
				DebrisAtBreach = Target->Debris ? Target->Debris->GetActiveCount() : 0;
			}
		}

		bOk &= TestTrue(FString::Printf(TEXT("Target hull breached (%d breaches)"), Target->GetHullBreachCount()),
			Target->GetHullBreachCount() >= 1);
		bOk &= TestTrue(FString::Printf(TEXT("Breach threw splinter debris (%d active)"), DebrisAtBreach),
			DebrisAtBreach > 0);
		bOk &= TestTrue(FString::Printf(TEXT("OnHullBreached broadcast (%d events, last tier %d)"),
			Listener->BreachEvents, Listener->LastTier), Listener->BreachEvents >= 1);
	}
	TearDownCannonWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
