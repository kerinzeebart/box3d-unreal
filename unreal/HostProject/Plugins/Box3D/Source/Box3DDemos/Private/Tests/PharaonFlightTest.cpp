// Copyright 2026 kerinzeebart. All Rights Reserved.

// Operation Pharaon chopper flight-model tests. Same transient-ticked-world
// pattern as Box3DComponentTest.cpp; the flight model is driven by calling the
// pawn's UpdateFlight()/winch functions directly (EnhancedInput is never
// simulated). Named Box3D.Pharaon.* so the existing "Automation RunTests Box3D"
// gate picks them up.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PharaonChopperPawn.h"

#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DDistanceJointComponent.h"
#include "Box3DWorldSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags PharaonTestFlags =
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

	// Spawn the chopper pawn with possession disabled (no player controller in a
	// transient world). Flight tuning is applied before BeginPlay.
	APharaonChopperPawn* SpawnChopper(UWorld* World, const FVector& Location, bool bAltitudeHold)
	{
		const FTransform Transform(FQuat::Identity, Location);
		APharaonChopperPawn* Pawn = World->SpawnActorDeferred<APharaonChopperPawn>(
			APharaonChopperPawn::StaticClass(), Transform);
		if (!Pawn)
		{
			return nullptr;
		}
		Pawn->AutoPossessPlayer = EAutoReceiveInput::Disabled;
		Pawn->bAltitudeHold = bAltitudeHold;
		Pawn->FinishSpawning(Transform);
		return Pawn;
	}

	// A code-built box body (used for the ground slab and winch cargo).
	UBox3DBodyComponent* SpawnBoxBody(UWorld* World, const FVector& Location,
		const FVector& HalfExtent, bool bStatic, float Density)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* BodyComp = NewObject<UBox3DBodyComponent>(Actor);
		Actor->SetRootComponent(BodyComp);
		BodyComp->BodyType = bStatic ? EBox3DBodyType::Static : EBox3DBodyType::Dynamic;
		BodyComp->SetWorldLocation(Location);
		BodyComp->RegisterComponent();

		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
		Shape->HalfExtent = HalfExtent;
		Shape->Density = Density;
		Shape->AttachToComponent(BodyComp, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();
		return BodyComp;
	}
}

// At the computed hover thrust (base collective, no altitude assist) the chopper
// neither climbs nor sinks: proves the thrust computation matches m*g through the
// UE<->Box3D unit conversions.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonHoverTest, "Box3D.Pharaon.HoverThrustSupportsWeight", PharaonTestFlags)
bool FPharaonHoverTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonHover"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { TearDownWorld(World); return false; }

		APharaonChopperPawn* Pawn = SpawnChopper(World, FVector(0, 0, 500.0), /*bAltitudeHold*/ false);
		if (!TestNotNull(TEXT("Pawn"), Pawn)) { TearDownWorld(World); return false; }

		bOk &= TestTrue(TEXT("Body valid after spawn"), Pawn->Body && Pawn->Body->HasValidBody());
		bOk &= TestTrue(TEXT("Hover thrust computed > 0"), Pawn->GetHoverThrustNewtons() > 0.0f);

		// Neutral collective, no cyclic/yaw -> raw hover thrust only.
		Pawn->SetCollectiveInput(0.0f);
		Pawn->SetCyclicInput(FVector2D::ZeroVector);
		Pawn->SetYawInput(0.0f);

		const double StartZ = Pawn->GetActorLocation().Z;
		double MaxDrift = 0.0;
		double MaxSpeed = 0.0;
		for (int32 i = 0; i < 120; ++i) // 2 s
		{
			Pawn->UpdateFlight(1.0f / 60.0f);
			Subsystem->Tick(1.0f / 60.0f);
			MaxDrift = FMath::Max(MaxDrift, FMath::Abs(Pawn->GetActorLocation().Z - StartZ));
			MaxSpeed = FMath::Max(MaxSpeed, FMath::Abs(Pawn->Body->GetLinearVelocity().Z));
		}

		bOk &= TestTrue(FString::Printf(TEXT("Vertical drift bounded (%.1f cm)"), MaxDrift), MaxDrift < 40.0);
		bOk &= TestTrue(FString::Printf(TEXT("Vertical speed near zero (%.1f cm/s)"), MaxSpeed), MaxSpeed < 40.0);
	}
	TearDownWorld(World);
	return bOk;
}

// Forward cyclic banks the chopper nose-forward (its up-vector tilts toward +X)
// and thrust-vectoring drives it forward (+X velocity).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonCyclicTest, "Box3D.Pharaon.CyclicTiltProducesLateralMotion", PharaonTestFlags)
bool FPharaonCyclicTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonCyclic"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { TearDownWorld(World); return false; }

		APharaonChopperPawn* Pawn = SpawnChopper(World, FVector(0, 0, 1000.0), /*bAltitudeHold*/ false);
		if (!TestNotNull(TEXT("Pawn"), Pawn)) { TearDownWorld(World); return false; }
		bOk &= TestTrue(TEXT("Body valid"), Pawn->Body && Pawn->Body->HasValidBody());

		// Climb power keeps it aloft while it tilts; full forward cyclic.
		Pawn->SetCollectiveInput(0.5f);
		Pawn->SetCyclicInput(FVector2D(1.0f, 0.0f));
		Pawn->SetYawInput(0.0f);

		for (int32 i = 0; i < 180; ++i) // 3 s
		{
			Pawn->UpdateFlight(1.0f / 60.0f);
			Subsystem->Tick(1.0f / 60.0f);
		}

		const FVector Up = Pawn->GetActorUpVector();
		const FVector Vel = Pawn->Body->GetLinearVelocity();
		bOk &= TestTrue(FString::Printf(TEXT("Nose pitched forward (up.X=%.2f > 0)"), Up.X), Up.X > 0.05);
		bOk &= TestTrue(FString::Printf(TEXT("Gained forward (+X) velocity (%.1f cm/s)"), Vel.X), Vel.X > 50.0);
	}
	TearDownWorld(World);
	return bOk;
}

// Hovering over a resting crate: winch attach + reel-in shortens the cable and
// lifts the crate; release drops it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonWinchTest, "Box3D.Pharaon.WinchPicksUpCargo", PharaonTestFlags)
bool FPharaonWinchTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakePlayWorld(TEXT("PharaonWinch"));
	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem)) { TearDownWorld(World); return false; }

		// Ground slab: top at Z=0.
		SpawnBoxBody(World, FVector(0, 0, -50.0), FVector(4000.0, 4000.0, 50.0), /*bStatic*/ true, 1000.0f);
		// Cargo crate (half-extent 30) resting on the slab at ~Z=30.
		UBox3DBodyComponent* Cargo = SpawnBoxBody(World, FVector(0, 0, 30.0), FVector(30.0, 30.0, 30.0), /*bStatic*/ false, 500.0f);
		bOk &= TestTrue(TEXT("Cargo body valid"), Cargo && Cargo->HasValidBody());

		// Chopper hovering directly above, altitude-held at its spawn height.
		APharaonChopperPawn* Pawn = SpawnChopper(World, FVector(0, 0, 400.0), /*bAltitudeHold*/ true);
		if (!TestNotNull(TEXT("Pawn"), Pawn)) { TearDownWorld(World); return false; }
		Pawn->SetCollectiveInput(0.0f);
		Pawn->SetCyclicInput(FVector2D::ZeroVector);
		Pawn->SetYawInput(0.0f);

		// Settle the hover and let the crate come to rest.
		for (int32 i = 0; i < 60; ++i)
		{
			Pawn->UpdateFlight(1.0f / 60.0f);
			Subsystem->Tick(1.0f / 60.0f);
		}

		const double CargoZBefore = Cargo->GetComponentLocation().Z;

		bOk &= TestTrue(TEXT("Winch attached to the crate"), Pawn->WinchAttach());
		bOk &= TestTrue(TEXT("Winch reports attached"), Pawn->IsWinchAttached());
		const float LengthBefore = Pawn->Winch->GetCurrentLength();
		bOk &= TestTrue(FString::Printf(TEXT("Cable formed with length %.1f cm"), LengthBefore), LengthBefore > 1.0f);

		// Reel in.
		Pawn->SetWinchReelInput(-1.0f);
		for (int32 i = 0; i < 180; ++i) // 3 s
		{
			Pawn->UpdateFlight(1.0f / 60.0f);
			Subsystem->Tick(1.0f / 60.0f);
		}

		const float LengthAfter = Pawn->Winch->GetCurrentLength();
		const double CargoZLifted = Cargo->GetComponentLocation().Z;
		bOk &= TestTrue(FString::Printf(TEXT("Cable shortened (%.1f -> %.1f cm)"), LengthBefore, LengthAfter),
			LengthAfter < LengthBefore - 50.0f);
		bOk &= TestTrue(FString::Printf(TEXT("Crate lifted (%.1f -> %.1f cm)"), CargoZBefore, CargoZLifted),
			CargoZLifted > CargoZBefore + 20.0);

		// Release: crate falls back.
		Pawn->SetWinchReelInput(0.0f);
		Pawn->WinchRelease();
		bOk &= TestFalse(TEXT("Winch reports detached"), Pawn->IsWinchAttached());
		for (int32 i = 0; i < 90; ++i) // 1.5 s
		{
			Pawn->UpdateFlight(1.0f / 60.0f);
			Subsystem->Tick(1.0f / 60.0f);
		}
		bOk &= TestTrue(TEXT("Crate dropped after release"), Cargo->GetComponentLocation().Z < CargoZLifted - 20.0);
	}
	TearDownWorld(World);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
