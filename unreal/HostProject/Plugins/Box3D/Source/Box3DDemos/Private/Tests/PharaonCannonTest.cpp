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
#include "PharaonCannonball.h"
#include "PharaonResourceComponent.h"
#include "PharaonSalvage.h"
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

#endif // WITH_DEV_AUTOMATION_TESTS
