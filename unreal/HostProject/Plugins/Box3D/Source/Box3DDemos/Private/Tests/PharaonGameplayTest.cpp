// Copyright 2026 kerinzeebart. All Rights Reserved.

// Operation Pharaon gameplay-loop (C-P5) tests: attack-boat seek + blast, the
// chopper gun flipping a skiff, the fuel/ammo resource model, and the game
// mode's lose condition. Same transient-ticked-world pattern as
// PharaonFlightTest.cpp/PharaonShipTest.cpp — actors are driven by calling their
// fixed-step entry points (UpdateSeek/UpdateResources/FireGunAt/UpdateWaves)
// directly alongside the subsystem tick; EnhancedInput is never simulated.
// Named Box3D.Pharaon.* so the "Automation RunTests Box3D" gate picks them up.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PharaonAttackBoat.h"
#include "PharaonChopperPawn.h"
#include "PharaonEnemyShip.h"
#include "PharaonGameMode.h"
#include "PharaonResourceComponent.h"
#include "PharaonShipPawn.h"

#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DWorldSubsystem.h"

#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags PharaonGameplayTestFlags =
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

	APharaonShipPawn* SpawnShip(UWorld* World, const FVector& Location, float WaterLevelZ)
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

	APharaonAttackBoat* SpawnBoat(UWorld* World, const FVector& Location, float FacingYaw,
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

	APharaonChopperPawn* SpawnChopper(UWorld* World, const FVector& Location, bool bAltitudeHold)
	{
		const FTransform Xf(FQuat::Identity, Location);
		APharaonChopperPawn* Pawn = World->SpawnActorDeferred<APharaonChopperPawn>(APharaonChopperPawn::StaticClass(), Xf);
		if (!Pawn)
		{
			return nullptr;
		}
		Pawn->AutoPossessPlayer = EAutoReceiveInput::Disabled;
		Pawn->bAltitudeHold = bAltitudeHold;
		Pawn->FinishSpawning(Xf);
		return Pawn;
	}
}

// Beginning a mission gives only the defended Monte Cristo an inexhaustible
// magazine. Hostile ships and standalone resource components retain the finite
// consumption rules used by AI balance and the helicopter loop.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonInfiniteAmmoPlayerOnlyTest,
	"Box3D.Pharaon.InfiniteAmmoIsPlayerOnly", PharaonGameplayTestFlags)
bool FPharaonInfiniteAmmoPlayerOnlyTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonInfiniteAmmo"));
	bool bOk = true;
	{
		APharaonShipPawn* Player = SpawnShip(World, FVector(0.0, 0.0, 60.0), 0.0f);
		const FTransform EnemyXf(FQuat::Identity, FVector(0.0, 6000.0, 60.0));
		APharaonEnemyShip* Enemy = World->SpawnActorDeferred<APharaonEnemyShip>(
			APharaonEnemyShip::StaticClass(), EnemyXf);
		if (Enemy)
		{
			Enemy->WaterLevelZ = 0.0f;
			Enemy->FinishSpawning(EnemyXf);
		}
		if (!TestNotNull(TEXT("Player"), Player) || !TestNotNull(TEXT("Enemy"), Enemy)
			|| !TestNotNull(TEXT("Player resources"), Player ? Player->Resources.Get() : nullptr)
			|| !TestNotNull(TEXT("Enemy resources"), Enemy ? Enemy->Resources.Get() : nullptr))
		{
			TearDownWorld(World);
			return false;
		}

		Player->Resources->SetAmmo(8);
		Enemy->Resources->SetAmmo(8);
		APlayerController* Controller = World->SpawnActor<APlayerController>();
		if (!TestNotNull(TEXT("Player controller"), Controller)) { TearDownWorld(World); return false; }
		Controller->Possess(Player);
		APharaonGameMode* Director = World->SpawnActor<APharaonGameMode>();
		if (!TestNotNull(TEXT("Director"), Director)) { TearDownWorld(World); return false; }
		Director->PatrolDuration = 1.0e6f;
		Director->BeginMission(Enemy); // stale authored/director reference must not override possession

		bOk &= TestTrue(TEXT("Mission player has infinite ammo"), Player->Resources->IsAmmoInfinite());
		bOk &= TestFalse(TEXT("Enemy magazine stays finite"), Enemy->Resources->IsAmmoInfinite());
		const int32 PlayerAmmo = Player->Resources->GetAmmo();
		const int32 EnemyAmmo = Enemy->Resources->GetAmmo();
		bOk &= TestTrue(TEXT("Player consumption succeeds"), Player->Resources->TryConsumeAmmo(3));
		bOk &= TestEqual(TEXT("Player magazine does not decrement"), Player->Resources->GetAmmo(), PlayerAmmo);
		bOk &= TestTrue(TEXT("Enemy consumption succeeds"), Enemy->Resources->TryConsumeAmmo(3));
		bOk &= TestEqual(TEXT("Enemy magazine decrements"), Enemy->Resources->GetAmmo(), EnemyAmmo - 3);
	}
	TearDownWorld(World);
	return bOk;
}

// A dry finite magazine reports once instead of flooding the log every AI tick.
// Restoring rounds rearms the warning for the next transition to empty.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonAmmoDryWarningEdgeTest,
	"Box3D.Pharaon.AmmoDryWarningIsEdgeTriggered", PharaonGameplayTestFlags)
bool FPharaonAmmoDryWarningEdgeTest::RunTest(const FString& Parameters)
{
	UPharaonResourceComponent* Resources = NewObject<UPharaonResourceComponent>();
	if (!TestNotNull(TEXT("Resources"), Resources))
	{
		return false;
	}

	AddExpectedError(TEXT("PHARAON-1 GUNS DRY"),
		EAutomationExpectedErrorFlags::Contains, 2);
	Resources->SetAmmo(0);
	TestFalse(TEXT("First dry trigger is rejected"), Resources->TryConsumeAmmo(1));
	TestFalse(TEXT("Repeated dry trigger is rejected without another warning"), Resources->TryConsumeAmmo(1));
	Resources->SetAmmo(1);
	TestTrue(TEXT("Restored round can be consumed"), Resources->TryConsumeAmmo(1));
	TestFalse(TEXT("New dry transition is rejected and warns again"), Resources->TryConsumeAmmo(1));
	return true;
}

// The director adopts authored man-o'-wars before spawning the missing fleet,
// while skiff waves use the escalated 5/7/9 cadence. Large enemies stay outside
// the skiff completion count but all target the defended player ship.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonMixedEnemyPopulationTest,
	"Box3D.Pharaon.MixedEnemyPopulation", PharaonGameplayTestFlags)
bool FPharaonMixedEnemyPopulationTest::RunTest(const FString& Parameters)
{
	bool bOk = true;
	bOk &= TestEqual(TEXT("Wave 1 has five skiffs"), APharaonGameMode::GetWaveSize(1), 5);
	bOk &= TestEqual(TEXT("Wave 2 has seven skiffs"), APharaonGameMode::GetWaveSize(2), 7);
	bOk &= TestEqual(TEXT("Wave 3 has nine skiffs"), APharaonGameMode::GetWaveSize(3), 9);

	UWorld* World = MakePlayWorld(TEXT("PharaonMixedEnemies"));
	{
		APharaonShipPawn* Player = SpawnShip(World, FVector(0.0, 0.0, 60.0), 0.0f);
		const FTransform AuthoredXf(FQuat::Identity, FVector(0.0, 8000.0, 60.0));
		APharaonEnemyShip* AuthoredEnemy = World->SpawnActorDeferred<APharaonEnemyShip>(
			APharaonEnemyShip::StaticClass(), AuthoredXf);
		if (AuthoredEnemy)
		{
			AuthoredEnemy->WaterLevelZ = 0.0f;
			AuthoredEnemy->FinishSpawning(AuthoredXf);
		}
		APharaonGameMode* Director = World->SpawnActor<APharaonGameMode>();
		if (!TestNotNull(TEXT("Player"), Player) || !TestNotNull(TEXT("Authored enemy"), AuthoredEnemy)
			|| !TestNotNull(TEXT("Director"), Director))
		{
			TearDownWorld(World);
			return false;
		}

		Director->PatrolDuration = 0.0f;
		Director->BeginMission(Player);
		bOk &= TestEqual(TEXT("Director maintains two large enemies"), Director->GetLargeEnemyCount(), 2);

		int32 LargeEnemyActors = 0;
		bool bAdoptedAuthored = false;
		for (TActorIterator<APharaonEnemyShip> It(World); It; ++It)
		{
			++LargeEnemyActors;
			bAdoptedAuthored |= (*It == AuthoredEnemy);
			bOk &= TestEqual(TEXT("Large enemy targets player"), It->TargetActor.Get(), static_cast<AActor*>(Player));
			bOk &= TestFalse(TEXT("Large enemy ammo remains finite"), It->Resources->IsAmmoInfinite());
		}
		bOk &= TestEqual(TEXT("Exactly two large enemy actors exist"), LargeEnemyActors, 2);
		bOk &= TestTrue(TEXT("Authored enemy was adopted"), bAdoptedAuthored);

		Director->UpdateWaves(DT);
		int32 Skiffs = 0;
		for (TActorIterator<APharaonAttackBoat> It(World); It; ++It)
		{
			++Skiffs;
		}
		bOk &= TestEqual(TEXT("First live wave spawned five skiffs"), Skiffs, 5);
		bOk &= TestEqual(TEXT("Skiff hostile count excludes large enemies"), Director->GetLiveHostileCount(), 5);
	}
	TearDownWorld(World);
	return bOk;
}

// A skiff spawned 3000 cm off an anchored ship closes the distance under its own
// seek, rams the hull, and detonates: the ship books measurable HullDamage and
// takes a velocity kick, and the boat despawns.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonAttackBoatTest, "Box3D.Pharaon.AttackBoatSeeksAndBlasts", PharaonGameplayTestFlags)
bool FPharaonAttackBoatTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonAttackBoat"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownWorld(World); return false; }
		Ship->SetSailSetting(0.0f);
		Ship->SetRudderInput(0.0f);

		// Let the ship settle to its draft before the attack.
		for (int32 i = 0; i < 300; ++i)
		{
			Ship->UpdateSail(DT);
			Sub->Tick(DT);
		}

		// Skiff 8000 cm to +X (clear of the 58 m hull's +2918 cm bow), bow pointed
		// at the ship (forward = -X, yaw 180).
		APharaonAttackBoat* Boat = SpawnBoat(World, FVector(8000.0, 0, 0.0), 180.0f, Ship, 0.0f);
		if (!TestNotNull(TEXT("Boat"), Boat)) { TearDownWorld(World); return false; }
		bOk &= TestTrue(TEXT("Boat body valid"), Boat->Body && Boat->Body->HasValidBody());

		const double StartDist = FVector::Dist2D(Boat->GetActorLocation(), Ship->GetActorLocation());

		bool bDetonated = false;
		double MinDist = StartDist;
		double ShipSpeedPeak = 0.0;
		int32 StepsAfterBlast = 0;
		for (int32 i = 0; i < 2400; ++i) // up to 40 s
		{
			if (IsValid(Boat))
			{
				MinDist = FMath::Min(MinDist, FVector::Dist2D(Boat->GetActorLocation(), Ship->GetActorLocation()));
				Boat->UpdateSeek(DT);
			}
			Ship->UpdateSail(DT);
			Sub->Tick(DT);

			if (!bDetonated && Ship->GetHullDamage() > 0.0f)
			{
				bDetonated = true;
			}
			if (bDetonated)
			{
				const FVector V = Ship->Body->GetLinearVelocity();
				ShipSpeedPeak = FMath::Max(ShipSpeedPeak, FVector(V.X, V.Y, 0).Size());
				if (++StepsAfterBlast > 12)
				{
					break;
				}
			}
		}

		bOk &= TestTrue(FString::Printf(TEXT("Skiff closed the range (%.0f -> %.0f cm)"), StartDist, MinDist),
			MinDist < StartDist - 1000.0);
		bOk &= TestTrue(TEXT("Skiff detonated on the hull"), bDetonated);
		bOk &= TestFalse(TEXT("Skiff despawned after the blast"), IsValid(Boat));
		bOk &= TestTrue(FString::Printf(TEXT("Ship booked hull damage (%.0f)"), Ship->GetHullDamage()),
			Ship->GetHullDamage() > 0.0f);
		// The kick is impulse / mass; against the ~4057 t hull a single skiff blast
		// (3e6 impulse) nudges it only a fraction of a cm/s, so the bar is small —
		// it proves the ram transferred momentum, not that it staggered the galleon.
		bOk &= TestTrue(FString::Printf(TEXT("Ship took a velocity kick (%.2f cm/s)"), ShipSpeedPeak),
			ShipSpeedPeak > 0.1);
	}
	TearDownWorld(World);
	return bOk;
}

// A gun round delivered to a skiff's gunwale (off-centre, top edge) flips it: the
// hull's up-vector goes past the capsize threshold and, sustained, the skiff is
// flagged dead in the water — seek/blast go inert.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonGunFlipTest, "Box3D.Pharaon.GunImpulseFlipsSkiff", PharaonGameplayTestFlags)
bool FPharaonGunFlipTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonGunFlip"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownWorld(World); return false; }

		// Lone skiff, no target (it just floats while we shoot it).
		APharaonAttackBoat* Boat = SpawnBoat(World, FVector(0, 0, 0.0), 0.0f, nullptr, 0.0f);
		if (!TestNotNull(TEXT("Boat"), Boat)) { TearDownWorld(World); return false; }
		bOk &= TestTrue(TEXT("Boat body valid"), Boat->Body && Boat->Body->HasValidBody());

		// Let it settle upright on the water first.
		for (int32 i = 0; i < 90; ++i)
		{
			Boat->UpdateSeek(DT);
			Sub->Tick(DT);
		}
		bOk &= TestTrue(FString::Printf(TEXT("Skiff floats upright pre-shot (up.Z=%.2f)"), Boat->GetActorUpVector().Z),
			Boat->GetActorUpVector().Z > 0.8);

		// The gunship is just the shooter object (spawned far off so its unpowered
		// free-fall can't touch the skiff). The round is aimed from open air 10 m
		// outboard of the +Y gunwale, raking down-and-inboard across the top edge
		// — a strong roll couple.
		const FVector BoatLoc = Boat->GetActorLocation();
		const FVector Gunwale = BoatLoc + FVector(0.0, Boat->HullHalfExtent.Y * 0.95, Boat->HullHalfExtent.Z * 0.95);
		APharaonChopperPawn* Gunship = SpawnChopper(World, FVector(0.0, 5000.0, 1000.0), /*altHold*/ false);
		if (!TestNotNull(TEXT("Gunship"), Gunship)) { TearDownWorld(World); return false; }

		const FVector AimStart = Gunwale + FVector(0.0, 1000.0, 80.0);
		const FVector AimDir = Gunwale - AimStart;
		const bool bHit = Gunship->FireGunAt(AimStart, AimDir);
		bOk &= TestTrue(TEXT("Gun round struck the skiff"), bHit);

		// Ride it out past the capsize-sustain window.
		for (int32 i = 0; i < 240; ++i) // 4 s
		{
			if (IsValid(Boat))
			{
				Boat->UpdateSeek(DT);
			}
			Sub->Tick(DT);
		}

		bOk &= TestTrue(FString::Printf(TEXT("Skiff capsized (up.Z=%.2f < 0.3)"), Boat->GetActorUpVector().Z),
			Boat->GetActorUpVector().Z < 0.3);
		bOk &= TestTrue(TEXT("Skiff flagged dead in the water"), Boat->IsDeadInTheWater());
		bOk &= TestFalse(TEXT("Dead skiff is no longer active"), Boat->IsActive());
	}
	TearDownWorld(World);
	return bOk;
}

// Fuel drains while thrusting airborne, refills once landed on the helipad, and
// a dry tank cuts thrust authority (the chopper can no longer hold altitude).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonFuelTest, "Box3D.Pharaon.FuelDrainsAndRefuelsOnHelipad", PharaonGameplayTestFlags)
bool FPharaonFuelTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonFuel"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownWorld(World); return false; }

		APharaonChopperPawn* Pawn = SpawnChopper(World, FVector(0, 0, 1000.0), /*altHold*/ true);
		if (!TestNotNull(TEXT("Pawn"), Pawn)) { TearDownWorld(World); return false; }
		UPharaonResourceComponent* Res = Pawn->Resources;
		if (!TestNotNull(TEXT("Resources"), Res)) { TearDownWorld(World); return false; }

		const float FuelFull = Res->GetFuel();
		bOk &= TestTrue(FString::Printf(TEXT("Starts fuelled (%.1f)"), FuelFull), FuelFull > 0.0f);

		// --- Drain: airborne, hard collective ---------------------------------
		Pawn->SetCollectiveInput(1.0f);
		for (int32 i = 0; i < 300; ++i) // 5 s
		{
			Res->UpdateResources(DT, Pawn->GetCollectiveMagnitude());
			Pawn->UpdateFlight(DT);
			Sub->Tick(DT);
		}
		const float FuelDrained = Res->GetFuel();
		bOk &= TestTrue(FString::Printf(TEXT("Fuel drained airborne (%.1f -> %.1f)"), FuelFull, FuelDrained),
			FuelDrained < FuelFull - 1.0f);

		// --- Refuel: simulate a helipad landing -------------------------------
		Res->SetHelipadContact(true);
		bOk &= TestTrue(TEXT("Reports landed on the pad"), Res->IsLanded());
		for (int32 i = 0; i < 120; ++i) // 2 s on the pad
		{
			Res->UpdateResources(DT, 0.0f);
			Sub->Tick(DT);
		}
		const float FuelRefuelled = Res->GetFuel();
		bOk &= TestTrue(FString::Printf(TEXT("Fuel refilled on the pad (%.1f -> %.1f)"), FuelDrained, FuelRefuelled),
			FuelRefuelled > FuelDrained + 1.0f);
		Res->SetHelipadContact(false);

		// --- Empty tank cuts thrust authority ---------------------------------
		Res->SetFuel(0.0f);
		bOk &= TestTrue(FString::Printf(TEXT("Dry tank cuts authority (%.2f)"), Res->GetThrustAuthorityScale()),
			Res->GetThrustAuthorityScale() < 0.5f);

		const double ZBefore = Pawn->GetActorLocation().Z;
		Pawn->SetCollectiveInput(0.0f); // altitude-hold would normally hold here
		for (int32 i = 0; i < 150; ++i) // 2.5 s
		{
			Res->UpdateResources(DT, 0.0f);
			Pawn->UpdateFlight(DT);
			Sub->Tick(DT);
		}
		const double ZAfter = Pawn->GetActorLocation().Z;
		bOk &= TestTrue(FString::Printf(TEXT("Dry chopper mushes down (%.0f -> %.0f cm)"), ZBefore, ZAfter),
			ZAfter < ZBefore - 100.0);
	}
	TearDownWorld(World);
	return bOk;
}

// Repeated hull hits drive the Monte Cristo's HullDamage past its threshold and
// the game mode transitions to Lost ("MONTE CRISTO IS LOST").
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonLoseTest, "Box3D.Pharaon.LoseWhenHullBreached", PharaonGameplayTestFlags)
bool FPharaonLoseTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonLose"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnShip(World, FVector(0, 0, 60.0), 0.0f);
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownWorld(World); return false; }

		APharaonGameMode* Director = World->SpawnActor<APharaonGameMode>(APharaonGameMode::StaticClass());
		if (!TestNotNull(TEXT("Director"), Director)) { TearDownWorld(World); return false; }
		Director->PatrolDuration = 1.0e6f; // never actually spawn a wave in this test
		Director->BeginMission(Ship);
		bOk &= TestEqual(TEXT("Starts in Patrol"), (int32)Director->GetMissionState(), (int32)EPharaonMissionState::Patrol);

		// Each ram delivers a full blast impulse; a handful breaches the hull.
		const float BlastPerHit = 3.0e6f;
		int32 Hits = 0;
		for (int32 i = 0; i < 12; ++i)
		{
			Ship->ApplyHullDamage(BlastPerHit);
			++Hits;
			Director->UpdateWaves(DT);
			if (Director->GetMissionState() == EPharaonMissionState::Lost)
			{
				break;
			}
		}

		bOk &= TestTrue(FString::Printf(TEXT("Hull breached after %d hits (damage %.0f > %.0f)"),
			Hits, Ship->GetHullDamage(), Ship->HullDamageThreshold),
			Ship->GetHullDamage() > Ship->HullDamageThreshold);
		bOk &= TestEqual(TEXT("Game mode reached Lost"), (int32)Director->GetMissionState(), (int32)EPharaonMissionState::Lost);
	}
	TearDownWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
