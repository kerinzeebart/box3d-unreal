// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "PharaonGameMode.generated.h"

class APharaonShipPawn;
class APharaonAttackBoat;
class APharaonEnemyShip;
class UCameraShakeBase;
class APlayerCameraManager;

/** Mission phases of the Operation Pharaon defense loop. */
UENUM(BlueprintType)
enum class EPharaonMissionState : uint8
{
	Patrol,       // calm; the sea is quiet before the first contact
	Wave,         // hostiles inbound; skiffs are on the water
	Intermission, // wave cleared; a breather before the next
	Won,          // survived TargetWaves
	Lost          // the Monte Cristo is gone
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPharaonMissionStateChanged, EPharaonMissionState, NewState);

/**
 * "Operation Pharaon" defense director + wave spawner. Runs a small state
 * machine over the mission: Patrol -> Wave 1 -> Intermission -> Wave 2 -> ...
 * escalating the hostile count each wave (WaveSize = 2 + N), until either the
 * player survives TargetWaves (Won) or a lose condition trips (Lost):
 *   - the Monte Cristo's HullDamage passes her threshold ("MONTE CRISTO IS
 *     LOST"),
 *   - she capsizes (up.Z below ShipCapsizeUpThreshold, sustained), or
 *   - more than CargoLossFraction of her tracked deck crates go overboard.
 *
 * Although it is an AGameModeBase (so it can be the map's mode), the arena
 * spawns it as a runtime director and calls BeginMission()/UpdateWaves()
 * directly; automation does the same, so the loop is fully drivable without a
 * possessed player. Nothing here touches plugin source.
 */
UCLASS()
class BOX3DDEMOS_API APharaonGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	APharaonGameMode();

	virtual void Tick(float DeltaSeconds) override;

	// --- Tuning --------------------------------------------------------------

	/** When used as the map's actual game mode: automatically arm the mission
	 *  against the first APharaonShipPawn found, AutoBeginDelaySeconds after
	 *  play starts (lets her settle to her draft). The arena and automation
	 *  call BeginMission() explicitly and are unaffected. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission")
	bool bAutoBeginMission = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission", meta = (ClampMin = "0"))
	float AutoBeginDelaySeconds = 3.0f;

	/** Waves the player must survive to win. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission", meta = (ClampMin = "1"))
	int32 TargetWaves = 3;

	/** Calm before the first wave, seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission", meta = (ClampMin = "0"))
	float PatrolDuration = 4.0f;

	/** Breather between waves, seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission", meta = (ClampMin = "0"))
	float IntermissionDuration = 6.0f;

	/** Radius the skiffs spawn at around the ship, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission", meta = (ClampMin = "0"))
	float SpawnRadius = 6000.0f;

	/** Fraction of the tracked deck crates lost overboard that loses the mission. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission", meta = (ClampMin = "0", ClampMax = "1"))
	float CargoLossFraction = 0.5f;

	/** Ship up.Z below this counts as capsizing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission", meta = (ClampMin = "-1", ClampMax = "1"))
	float ShipCapsizeUpThreshold = 0.2f;

	/** Sustained capsize time that loses the mission, seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission", meta = (ClampMin = "0"))
	float ShipCapsizeSustainSeconds = 3.0f;

	/** Class of hostile spawned each wave. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission")
	TSubclassOf<APharaonAttackBoat> BoatClass;

	/** Water plane the skiffs spawn on, world Z (cm). Defaults from the ship. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission")
	float WaterLevelZ = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Mission", meta = (ClampMin = "0"))
	float FluidDensity = 1000.0f;

	/** Fired on every state transition (HUD hook). */
	UPROPERTY(BlueprintAssignable, Category = "Pharaon|Mission")
	FPharaonMissionStateChanged OnMissionStateChanged;

	// --- Combat juice (camera shake + kill-shot slow-mo) ---------------------
	// C++ ships the hooks and the shakes; sounds/Niagara stay Blueprint bindings
	// on the ship/flooding dispatchers (OnHullBreached, OnSinkingStateChanged).

	/** Sharp shake played on the OWN ship's OnHullBreached (defaults to
	 *  UPharaonBreachShake; artists can swap it in the CDO / a BP subclass). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Juice")
	TSubclassOf<UCameraShakeBase> BreachShakeClass;

	/** Low continuous sway looped while the OWN ship is flooding (defaults to
	 *  UPharaonFloodSwayShake). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Juice")
	TSubclassOf<UCameraShakeBase> FloodSwayShakeClass;

	/** Scale of the breach shake. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Juice", meta = (ClampMin = "0"))
	float BreachShakeScale = 1.0f;

	/** Flooded-water volume (liters) above which the own-ship sway loop plays. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Juice", meta = (ClampMin = "0"))
	float FloodSwayLitersThreshold = 50.0f;

	/** Global time dilation held during the kill-shot slow-mo (< 1 = slower). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Juice", meta = (ClampMin = "0.05", ClampMax = "1"))
	float SlowMoDilation = 0.4f;

	/** REAL seconds the kill-shot slow-mo holds before restoring normal time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Juice", meta = (ClampMin = "0"))
	float SlowMoRealSeconds = 1.0f;

	/** Bind an enemy man-o'-war's sinking to the kill-shot slow-mo. Whoever spawns
	 *  a hostile APharaonEnemyShip calls this (the wave loop is unchanged, so
	 *  existing missions/tests are unaffected). */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Juice")
	void RegisterEnemyShip(APharaonEnemyShip* Enemy);

	// --- API (also the automation entry points) ------------------------------

	/** Arm the mission against InShip (the Monte Cristo). Snapshots her deck
	 *  cargo and enters Patrol. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Mission")
	void BeginMission(APharaonShipPawn* InShip);

	/** Advance the state machine one frame. Called from Tick; automation calls it
	 *  directly. */
	void UpdateWaves(float DeltaSeconds);

	UFUNCTION(BlueprintCallable, Category = "Pharaon|Mission")
	EPharaonMissionState GetMissionState() const { return State; }

	UFUNCTION(BlueprintCallable, Category = "Pharaon|Mission")
	int32 GetCurrentWave() const { return CurrentWave; }

	/** Skiffs still hunting (spawned, alive, not dead-in-the-water). */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Mission")
	int32 GetLiveHostileCount() const;

private:
	void EnterState(EPharaonMissionState NewState);
	void SpawnWave(int32 WaveNumber);
	int32 CountOverboardCargo() const;
	bool CheckLoseConditions(float DeltaSeconds);

	// --- Juice plumbing ------------------------------------------------------
	/** Own-ship breach -> sharp camera shake. */
	UFUNCTION()
	void HandleOwnShipBreached(FVector WorldPoint, int32 Tier, bool bBelowWaterline);
	/** Enemy man-o'-war crossed into sinking -> kill-shot slow-mo. */
	UFUNCTION()
	void HandleEnemySinking(bool bSinking);
	/** Poll own-ship flooding each frame and run the continuous sway loop. */
	void UpdateOwnShipFloodJuice();
	/** Timer callback: restore normal global time after the slow-mo. */
	void RestoreTimeDilation();
	APlayerCameraManager* GetOwnCameraManager() const;

	UPROPERTY(Transient)
	TObjectPtr<APharaonShipPawn> Ship;

	UPROPERTY(Transient)
	TArray<TObjectPtr<APharaonAttackBoat>> ActiveBoats;

	// Live sway-loop instance (own ship flooding), so it can be stopped.
	UPROPERTY(Transient)
	TObjectPtr<UCameraShakeBase> FloodSwayInstance;

	FTimerHandle SlowMoTimerHandle;
	bool bSwayActive = false;

	EPharaonMissionState State = EPharaonMissionState::Patrol;
	int32 CurrentWave = 0;
	float StateTimer = 0.0f;
	float ShipCapsizeTimer = 0.0f;
	int32 InitialCargoCount = 0;
	bool bMissionActive = false;
	float AutoBeginTimer = 0.0f;
};
