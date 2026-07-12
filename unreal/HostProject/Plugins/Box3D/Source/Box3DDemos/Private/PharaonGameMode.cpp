// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonGameMode.h"
#include "PharaonLog.h"
#include "PharaonAttackBoat.h"
#include "PharaonEnemyShip.h"
#include "PharaonShakes.h"
#include "PharaonShipPawn.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DFloodingComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

APharaonGameMode::APharaonGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	BoatClass = APharaonAttackBoat::StaticClass();

	// Drop-in playable: as a map's game mode this spawns the Monte Cristo at the
	// PlayerStart, already possessed — an empty map with water becomes the game.
	// (Ignored when the class is merely spawned as a runtime director.)
	DefaultPawnClass = APharaonShipPawn::StaticClass();

	// Combat-juice shakes default to the C++ shakes; artists swap them in the CDO.
	BreachShakeClass = UPharaonBreachShake::StaticClass();
	FloodSwayShakeClass = UPharaonFloodSwayShake::StaticClass();
}

void APharaonGameMode::BeginMission(APharaonShipPawn* InShip)
{
	Ship = InShip;
	CurrentWave = 0;
	StateTimer = 0.0f;
	ShipCapsizeTimer = 0.0f;
	ActiveBoats.Reset();

	if (Ship)
	{
		WaterLevelZ = Ship->WaterLevelZ;
		FluidDensity = Ship->FluidDensity;
		InitialCargoCount = Ship->GetDeckCargo().Num();
		// FRACTURE playtest: "remove the unnecessary camera shake on impacts." The
		// own-ship OnHullBreached -> HandleOwnShipBreached (sharp UPharaonBreachShake)
		// binding is intentionally NOT armed here. The shake class and the hook stay
		// in place for a later camera-system pass; only the trigger is removed. The
		// gentle flood sway (UpdateOwnShipFloodJuice) is untouched — it signals
		// flooding and reads well.
	}
	bMissionActive = true;

	UE_LOG(LogPharaon, Log,
		TEXT("MONTE CRISTO SYSTEM DIAGNOSTICS - MISSION ARMED: DEFEND FOR %d WAVES, %d CRATES ON DECK, HULL %.0f%%"),
		TargetWaves, InitialCargoCount, Ship ? Ship->GetHullIntegrityPercent() : 0.0f);

	EnterState(EPharaonMissionState::Patrol);
}

void APharaonGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Auto-arm when running as the map's real game mode: find the Monte Cristo
	// (usually our own DefaultPawnClass spawn) once she has had a moment to
	// settle to her draft. One-shot — a finished mission stays finished.
	if (bAutoBeginMission && !bMissionActive && State != EPharaonMissionState::Won &&
		State != EPharaonMissionState::Lost)
	{
		AutoBeginTimer += DeltaSeconds;
		if (AutoBeginTimer >= AutoBeginDelaySeconds)
		{
			if (UWorld* World = GetWorld())
			{
				TActorIterator<APharaonShipPawn> It(World);
				if (It)
				{
					BeginMission(*It);
				}
			}
		}
	}

	if (bMissionActive)
	{
		UpdateWaves(DeltaSeconds);
	}

	// Continuous flooding sway runs off the own-ship flood volume, independent of
	// the wave state (she can be foundering during an Intermission too).
	UpdateOwnShipFloodJuice();
}

void APharaonGameMode::EnterState(EPharaonMissionState NewState)
{
	State = NewState;
	StateTimer = 0.0f;

	switch (NewState)
	{
	case EPharaonMissionState::Patrol:
		UE_LOG(LogPharaon, Log, TEXT("MONTE CRISTO OPS: PATROL - SEA STATE CALM, PHARAON-1 ON OVERWATCH"));
		break;
	case EPharaonMissionState::Wave:
		UE_LOG(LogPharaon, Warning,
			TEXT("MONTE CRISTO OPS: WAVE %d INBOUND - %d HOSTILE SKIFFS CLOSING, HULL %.0f%%"),
			CurrentWave, GetLiveHostileCount(), Ship ? Ship->GetHullIntegrityPercent() : 0.0f);
		break;
	case EPharaonMissionState::Intermission:
		UE_LOG(LogPharaon, Log,
			TEXT("MONTE CRISTO OPS: WAVE %d CLEARED - %d/%d, HULL %.0f%%, STAND BY"),
			CurrentWave, CurrentWave, TargetWaves, Ship ? Ship->GetHullIntegrityPercent() : 0.0f);
		break;
	case EPharaonMissionState::Won:
		bMissionActive = false;
		UE_LOG(LogPharaon, Log,
			TEXT("MONTE CRISTO OPS: ALL %d WAVES SURVIVED - THE PHARAON HELD THE LINE, HULL %.0f%%"),
			TargetWaves, Ship ? Ship->GetHullIntegrityPercent() : 0.0f);
		break;
	case EPharaonMissionState::Lost:
		bMissionActive = false;
		break;
	}

	OnMissionStateChanged.Broadcast(NewState);
}

void APharaonGameMode::UpdateWaves(float DeltaSeconds)
{
	if (State == EPharaonMissionState::Won || State == EPharaonMissionState::Lost)
	{
		return;
	}

	// Lose conditions are checked in every active phase.
	if (CheckLoseConditions(DeltaSeconds))
	{
		return;
	}

	StateTimer += DeltaSeconds;

	switch (State)
	{
	case EPharaonMissionState::Patrol:
		if (StateTimer >= PatrolDuration)
		{
			CurrentWave = 1;
			SpawnWave(CurrentWave);
			EnterState(EPharaonMissionState::Wave);
		}
		break;

	case EPharaonMissionState::Wave:
		if (GetLiveHostileCount() == 0)
		{
			if (CurrentWave >= TargetWaves)
			{
				EnterState(EPharaonMissionState::Won);
			}
			else
			{
				EnterState(EPharaonMissionState::Intermission);
			}
		}
		break;

	case EPharaonMissionState::Intermission:
		if (StateTimer >= IntermissionDuration)
		{
			++CurrentWave;
			SpawnWave(CurrentWave);
			EnterState(EPharaonMissionState::Wave);
		}
		break;

	default:
		break;
	}
}

void APharaonGameMode::SpawnWave(int32 WaveNumber)
{
	ActiveBoats.Reset();
	UWorld* World = GetWorld();
	if (!World || !Ship)
	{
		return;
	}

	const int32 WaveSize = 2 + WaveNumber;             // escalate each wave
	const FVector ShipLoc = Ship->GetActorLocation();
	UClass* SpawnClass = BoatClass ? *BoatClass : APharaonAttackBoat::StaticClass();

	for (int32 i = 0; i < WaveSize; ++i)
	{
		// Random bearing around the ship; jittered so a wave fans in from all
		// quarters rather than a firing line.
		const float Bearing = FMath::FRandRange(0.0f, 2.0f * PI);
		const FVector Offset(FMath::Cos(Bearing) * SpawnRadius, FMath::Sin(Bearing) * SpawnRadius, 0.0f);
		const FVector SpawnLoc(ShipLoc.X + Offset.X, ShipLoc.Y + Offset.Y, WaterLevelZ);

		// Face the ship at spawn so forward thrust bites immediately.
		const FRotator Facing = (-Offset).Rotation();
		const FTransform Xf(Facing, SpawnLoc);

		APharaonAttackBoat* Boat = World->SpawnActorDeferred<APharaonAttackBoat>(SpawnClass, Xf);
		if (!Boat)
		{
			continue;
		}
		Boat->TargetShip = Ship;
		Boat->WaterLevelZ = WaterLevelZ;
		Boat->FluidDensity = FluidDensity;
		Boat->FinishSpawning(Xf);
		ActiveBoats.Add(Boat);
	}

	UE_LOG(LogPharaon, Warning,
		TEXT("MONTE CRISTO RADAR: WAVE %d - %d HOSTILE CONTACTS BEARING IN AT %.0f M"),
		WaveNumber, ActiveBoats.Num(), SpawnRadius / 100.0f);
}

int32 APharaonGameMode::GetLiveHostileCount() const
{
	int32 Live = 0;
	for (const TObjectPtr<APharaonAttackBoat>& Boat : ActiveBoats)
	{
		if (IsValid(Boat) && !Boat->IsDeadInTheWater())
		{
			++Live;
		}
	}
	return Live;
}

// --- Combat juice: camera shake + kill-shot slow-mo -------------------------

APlayerCameraManager* APharaonGameMode::GetOwnCameraManager() const
{
	const UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? PC->PlayerCameraManager : nullptr;
}

void APharaonGameMode::RegisterEnemyShip(APharaonEnemyShip* Enemy)
{
	if (!Enemy || !Enemy->Flooding)
	{
		return;
	}
	// The enemy's flooding crosses 0.5 capacity => she is going down => kill shot.
	Enemy->Flooding->OnSinkingStateChanged.AddUniqueDynamic(this, &APharaonGameMode::HandleEnemySinking);
	UE_LOG(LogPharaon, Log, TEXT("MONTE CRISTO FIRE CONTROL: HOSTILE MAN-O-WAR MARKED FOR THE KILL-SHOT DIRECTOR"));
}

void APharaonGameMode::HandleOwnShipBreached(FVector /*WorldPoint*/, int32 /*Tier*/, bool /*bBelowWaterline*/)
{
	if (!BreachShakeClass)
	{
		return;
	}
	if (APlayerCameraManager* CM = GetOwnCameraManager())
	{
		CM->StartCameraShake(BreachShakeClass, BreachShakeScale);
	}
}

void APharaonGameMode::HandleEnemySinking(bool bSinking)
{
	if (!bSinking)
	{
		return; // only the crossing INTO sinking triggers the kill shot
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Slow the whole world for the kill shot. Because SetGlobalTimeDilation scales
	// the engine DeltaTime that feeds UBox3DWorldSubsystem's fixed-step
	// accumulator, the SIM slows coherently with the render — it stays
	// deterministic in SIM time (fewer fixed steps per real second, each identical).
	UGameplayStatics::SetGlobalTimeDilation(World, SlowMoDilation);
	UE_LOG(LogPharaon, Warning, TEXT("MONTE CRISTO: HOSTILE MAN-O-WAR IS GOING DOWN - KILL SHOT, TIME AT %.0f%%"),
		SlowMoDilation * 100.0f);

	// Restore after SlowMoRealSeconds of REAL time. Timers run on dilated world
	// time, so schedule for (real * dilation) world-seconds to land at real time.
	const float WorldDelay = FMath::Max(KINDA_SMALL_NUMBER, SlowMoRealSeconds * SlowMoDilation);
	World->GetTimerManager().SetTimer(SlowMoTimerHandle, this, &APharaonGameMode::RestoreTimeDilation, WorldDelay, false);
}

void APharaonGameMode::RestoreTimeDilation()
{
	if (UWorld* World = GetWorld())
	{
		UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
	}
}

void APharaonGameMode::UpdateOwnShipFloodJuice()
{
	if (!Ship || !Ship->Flooding)
	{
		return;
	}
	const bool bFlooding = Ship->Flooding->GetTotalFloodedLiters() > FloodSwayLitersThreshold;
	APlayerCameraManager* CM = GetOwnCameraManager();

	if (bFlooding && !bSwayActive)
	{
		if (CM && FloodSwayShakeClass)
		{
			FloodSwayInstance = CM->StartCameraShake(FloodSwayShakeClass, 1.0f);
		}
		bSwayActive = true;
	}
	else if (!bFlooding && bSwayActive)
	{
		if (CM && FloodSwayInstance)
		{
			CM->StopCameraShake(FloodSwayInstance, /*bImmediately*/ false);
		}
		FloodSwayInstance = nullptr;
		bSwayActive = false;
	}
}

int32 APharaonGameMode::CountOverboardCargo() const
{
	if (!Ship)
	{
		return 0;
	}
	const FTransform ShipXf = Ship->GetActorTransform();
	const double FootprintX = Ship->KeelHalfExtent.X * 1.4;
	const double FootprintY = Ship->KeelHalfExtent.Y * 1.6;

	int32 Overboard = 0;
	for (const TWeakObjectPtr<ABox3DBodyActor>& CrateWeak : Ship->GetDeckCargo())
	{
		ABox3DBodyActor* Crate = CrateWeak.Get();
		if (!Crate)
		{
			++Overboard; // destroyed/gone counts as lost
			continue;
		}
		const FVector World = Crate->GetActorLocation();
		const FVector Local = ShipXf.InverseTransformPosition(World);
		const bool bAwash = World.Z < double(WaterLevelZ); // crate centre dropped below the waterline
		const bool bOffHull = FMath::Abs(Local.X) > FootprintX || FMath::Abs(Local.Y) > FootprintY;
		if (bAwash || bOffHull)
		{
			++Overboard;
		}
	}
	return Overboard;
}

bool APharaonGameMode::CheckLoseConditions(float DeltaSeconds)
{
	if (!Ship)
	{
		return false;
	}

	// 1) Hull breached.
	if (Ship->GetHullDamage() > Ship->HullDamageThreshold)
	{
		UE_LOG(LogPharaon, Warning,
			TEXT("MONTE CRISTO IS LOST - HULL BREACHED (DAMAGE %.0f > %.0f), ABANDON SHIP"),
			Ship->GetHullDamage(), Ship->HullDamageThreshold);
		EnterState(EPharaonMissionState::Lost);
		return true;
	}

	// 2) Capsized (sustained).
	if (Ship->GetActorUpVector().Z < ShipCapsizeUpThreshold)
	{
		ShipCapsizeTimer += DeltaSeconds;
		if (ShipCapsizeTimer >= ShipCapsizeSustainSeconds)
		{
			UE_LOG(LogPharaon, Warning,
				TEXT("MONTE CRISTO IS LOST - CAPSIZED (up.Z=%.2f), SHE'S GOING OVER"),
				Ship->GetActorUpVector().Z);
			EnterState(EPharaonMissionState::Lost);
			return true;
		}
	}
	else
	{
		ShipCapsizeTimer = 0.0f;
	}

	// 3) Cargo lost overboard.
	if (InitialCargoCount > 0)
	{
		const int32 Overboard = CountOverboardCargo();
		if (double(Overboard) > double(InitialCargoCount) * CargoLossFraction)
		{
			UE_LOG(LogPharaon, Warning,
				TEXT("MONTE CRISTO IS LOST - CARGO OVERBOARD (%d/%d CRATES), THE MANIFEST IS GONE"),
				Overboard, InitialCargoCount);
			EnterState(EPharaonMissionState::Lost);
			return true;
		}
	}

	return false;
}
