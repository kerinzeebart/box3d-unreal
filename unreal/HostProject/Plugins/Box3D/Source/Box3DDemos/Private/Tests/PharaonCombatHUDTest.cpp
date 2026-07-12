// Copyright 2026 kerinzeebart. All Rights Reserved.

// Operation Pharaon combat-HUD (cosmetic UI) test. The HUD is a pure-C++
// UUserWidget; its on-screen Slate tree is built only in-game (RebuildWidget with
// a viewport owner). Headless automation cannot stand up a viewport-owning widget,
// so — per the task brief's explicit escape hatch — this exercises the widget's
// DATA model instead: the NewObject'd widget's gameplay polling against a real
// ship, its event-feed lifecycle, the delegate handlers, and the pure display
// helpers. All of that is the actual logic worth pinning; the Slate build carries
// no logic beyond wiring. Same transient-ticked-world pattern as the other
// Box3D.Pharaon.* tests. Named Box3D.* so the automation gate picks it up.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PharaonCombatHUDWidget.h"
#include "PharaonResourceComponent.h"
#include "PharaonShipPawn.h"

#include "Box3DWorldSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags PharaonHUDTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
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

	APharaonShipPawn* SpawnShip(UWorld* World, const FVector& Location)
	{
		const FTransform Xf(FQuat::Identity, Location);
		APharaonShipPawn* Ship = World->SpawnActorDeferred<APharaonShipPawn>(APharaonShipPawn::StaticClass(), Xf);
		if (!Ship)
		{
			return nullptr;
		}
		Ship->AutoPossessPlayer = EAutoReceiveInput::Disabled;
		Ship->WaterLevelZ = 0.0f;
		Ship->FinishSpawning(Xf);
		return Ship;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonCombatHUDTest, "Box3D.Pharaon.CombatHUDConstructs", PharaonHUDTestFlags)
bool FPharaonCombatHUDTest::RunTest(const FString& Parameters)
{
	// --- Pure display helpers (no world needed) ------------------------------
	bool bOk = true;
	bOk &= TestEqual(TEXT("Reload fill loaded"), UPharaonCombatHUDWidget::ComputeReloadFill(0.0f, 4.0f), 1.0f);
	bOk &= TestEqual(TEXT("Reload fill just fired"), UPharaonCombatHUDWidget::ComputeReloadFill(4.0f, 4.0f), 0.0f);
	bOk &= TestEqual(TEXT("Reload fill mid"), UPharaonCombatHUDWidget::ComputeReloadFill(2.0f, 4.0f), 0.5f);
	bOk &= TestEqual(TEXT("Reload fill zero cadence"), UPharaonCombatHUDWidget::ComputeReloadFill(1.0f, 0.0f), 1.0f);
	bOk &= TestEqual(TEXT("Hull fill pristine"), UPharaonCombatHUDWidget::ComputeHullFill(0.0f, 100.0f), 1.0f);
	bOk &= TestEqual(TEXT("Hull fill dead"), UPharaonCombatHUDWidget::ComputeHullFill(100.0f, 100.0f), 0.0f);
	bOk &= TestEqual(TEXT("Hull fill clamps past threshold"), UPharaonCombatHUDWidget::ComputeHullFill(200.0f, 100.0f), 0.0f);
	// Flood scales against the 0.5-capacity sinking threshold: 50 L of a 200 L hull
	// is 50 / (0.5*200) = 0.5.
	bOk &= TestEqual(TEXT("Flood fill half"), UPharaonCombatHUDWidget::ComputeFloodFill(50.0f, 200.0f), 0.5f);
	bOk &= TestEqual(TEXT("Flood fill unknown capacity"), UPharaonCombatHUDWidget::ComputeFloodFill(10.0f, 0.0f), 0.0f);

	bOk &= TestEqual(TEXT("Own breach line"),
		UPharaonCombatHUDWidget::FormatBreachLine(false, 2, true), FString(TEXT("HULL BREACH T2 (below waterline)")));
	bOk &= TestEqual(TEXT("Enemy breach line"),
		UPharaonCombatHUDWidget::FormatBreachLine(true, 3, false), FString(TEXT("ENEMY BREACH T3")));
	bOk &= TestEqual(TEXT("Own part-lost line"),
		UPharaonCombatHUDWidget::FormatPartLostLine(false, FName(TEXT("Main Mast"))), FString(TEXT("LOST: Main Mast")));
	bOk &= TestEqual(TEXT("Enemy part-lost line"),
		UPharaonCombatHUDWidget::FormatPartLostLine(true, FName(TEXT("Anchor"))), FString(TEXT("ENEMY LOST: Anchor")));
	bOk &= TestEqual(TEXT("Part display name"),
		APharaonShipPawn::GetPartDisplayName(2), FName(TEXT("Main Mast")));

	UWorld* World = MakePlayWorld(TEXT("PharaonHUD"));
	{
		UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Sub)) { TearDownWorld(World); return false; }

		APharaonShipPawn* Ship = SpawnShip(World, FVector(0, 0, 60.0));
		if (!TestNotNull(TEXT("Ship"), Ship)) { TearDownWorld(World); return false; }

		// Construct the widget as a UObject (no viewport). This is the headless
		// "construct" path: the Slate tree is intentionally not built here.
		UPharaonCombatHUDWidget* HUD = NewObject<UPharaonCombatHUDWidget>(World);
		if (!TestNotNull(TEXT("HUD widget constructed"), HUD)) { TearDownWorld(World); return false; }
		HUD->SetTrackedShip(Ship);

		// --- Polling pulls the ship's live numbers into the cached values --------
		// Stage a distinctive ammo count within the hull's magazine capacity
		// (SetAmmo clamps to it), then confirm the poll mirrors the live getter.
		if (Ship->Resources)
		{
			Ship->Resources->SetAmmo(FMath::Min(7, Ship->Resources->AmmoCapacity));
		}
		HUD->PollGameplay();
		bOk &= TestEqual(TEXT("HUD polled ammo mirrors the getter"),
			HUD->Ammo, Ship->Resources ? Ship->Resources->GetAmmo() : 0);
		bOk &= TestTrue(TEXT("Polled ammo is the staged count"),
			!Ship->Resources || HUD->Ammo == FMath::Min(7, Ship->Resources->AmmoCapacity));
		bOk &= TestEqual(TEXT("Pristine hull reads full"), HUD->HullFill, 1.0f);
		bOk &= TestTrue(TEXT("At-rest ship reads ~0 kn"), FMath::IsNearlyZero(HUD->SpeedKnots, 0.5f));
		bOk &= TestTrue(TEXT("Reload bars start loaded"), HUD->PortReloadFill > 0.99f && HUD->StarboardReloadFill > 0.99f);
		bOk &= TestEqual(TEXT("No flooding => empty flood gauge"), HUD->FloodFill, 0.0f);

		// Damage the hull; the gauge falls.
		Ship->ApplyHullDamage(Ship->HullDamageThreshold * 0.5f);
		HUD->PollGameplay();
		bOk &= TestTrue(FString::Printf(TEXT("Hull gauge falls with damage (%.2f)"), HUD->HullFill),
			HUD->HullFill < 0.99f && HUD->HullFill > 0.0f);

		// --- Event feed lifecycle -----------------------------------------------
		HUD->PushEventLine(TEXT("ONE"));
		HUD->PushEventLine(TEXT("TWO"));
		HUD->PushEventLine(TEXT("THREE"));
		HUD->PushEventLine(TEXT("FOUR"));
		HUD->PushEventLine(TEXT("FIVE")); // 5th pushes the oldest out (cap = 4)
		bOk &= TestEqual(TEXT("Feed capped at 4"), HUD->GetActiveEventCount(), 4);
		bOk &= TestEqual(TEXT("Newest first"), HUD->GetFeedLine(0), FString(TEXT("FIVE")));
		bOk &= TestEqual(TEXT("Oldest surviving line"), HUD->GetFeedLine(3), FString(TEXT("TWO")));

		// Lines expire after their lifetime (engine time; cosmetic).
		HUD->TickFeed(HUD->EventLifeSeconds + 1.0f);
		bOk &= TestEqual(TEXT("Feed empties after expiry"), HUD->GetActiveEventCount(), 0);

		// --- Delegate handlers push formatted lines -----------------------------
		HUD->HandleOwnHullBreached(FVector::ZeroVector, 2, true);
		bOk &= TestEqual(TEXT("Own-breach handler formats the line"),
			HUD->GetFeedLine(0), FString(TEXT("HULL BREACH T2 (below waterline)")));
		HUD->HandleEnemySinking(true);
		bOk &= TestEqual(TEXT("Enemy-sinking handler line"),
			HUD->GetFeedLine(0), FString(TEXT("ENEMY SHIP IS GOING DOWN")));
		HUD->HandleEnemyPartFractured(FName(TEXT("Wheel")));
		bOk &= TestEqual(TEXT("Enemy part-fracture handler line"),
			HUD->GetFeedLine(0), FString(TEXT("ENEMY LOST: Wheel")));

		// Salvage drop handler pushes its reason label straight to the feed.
		HUD->HandleSalvageDropped(FName(TEXT("SALVAGE IN THE WATER")));
		bOk &= TestEqual(TEXT("Salvage-dropped handler line"),
			HUD->GetFeedLine(0), FString(TEXT("SALVAGE IN THE WATER")));

		// --- Lazy re-resolve (brief §5): a HUD created before the ship is set polls
		// cleanly (no crash, no stale values), and picking up the ship after
		// construction makes its numbers appear on the next poll — the fix for "ammo
		// isn't updating" when the HUD's ship ref is set before possession. ---
		UPharaonCombatHUDWidget* LateHUD = NewObject<UPharaonCombatHUDWidget>(World);
		if (!TestNotNull(TEXT("Late HUD constructed"), LateHUD)) { TearDownWorld(World); return false; }
		LateHUD->PollGameplay(); // no tracked ship, no owning player: a safe no-op
		bOk &= TestEqual(TEXT("No ship => ammo stays zero"), LateHUD->Ammo, 0);

		const int32 Staged = Ship->Resources ? FMath::Min(5, Ship->Resources->AmmoCapacity) : 0;
		if (Ship->Resources)
		{
			Ship->Resources->SetAmmo(Staged);
		}
		LateHUD->SetTrackedShip(Ship);
		LateHUD->PollGameplay();
		bOk &= TestEqual(TEXT("Ship set after construction => ammo appears on the next poll"),
			LateHUD->Ammo, Ship->Resources ? Ship->Resources->GetAmmo() : 0);
	}
	TearDownWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
