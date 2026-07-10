// Copyright 2026 kerinzeebart. All Rights Reserved.

// Phase 1 additions in a real (transient, ticked) game world: capsule shape
// rest height and the instanced-bodies fast path (same pattern as
// Box3DComponentTest.cpp).

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DCapsuleShapeComponent.h"
#include "Box3DInstancedBodiesComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags Box3DPhase1TestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DCapsuleRestTest, "Box3D.Components.CapsuleRestsOnSlab", Box3DPhase1TestFlags)
bool FBox3DCapsuleRestTest::RunTest(const FString& Parameters)
{
	// Upright capsule (r=25, half height 50) dropped onto a box slab whose top
	// is at Z=0: must rest at Z = HalfHeight + Radius = 75 cm.
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DCapsuleRestTest"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			return false;
		}

		AActor* GroundActor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* GroundBody = NewObject<UBox3DBodyComponent>(GroundActor);
		GroundActor->SetRootComponent(GroundBody);
		GroundBody->BodyType = EBox3DBodyType::Static;
		GroundBody->SetWorldLocation(FVector(0, 0, -50.0));
		GroundBody->RegisterComponent();
		UBox3DBoxShapeComponent* Slab = NewObject<UBox3DBoxShapeComponent>(GroundActor);
		Slab->HalfExtent = FVector(5000.0, 5000.0, 50.0);
		Slab->AttachToComponent(GroundBody, FAttachmentTransformRules::KeepRelativeTransform);
		Slab->RegisterComponent();

		AActor* CapsuleActor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* CapsuleBody = NewObject<UBox3DBodyComponent>(CapsuleActor);
		CapsuleActor->SetRootComponent(CapsuleBody);
		CapsuleBody->BodyType = EBox3DBodyType::Dynamic;
		CapsuleBody->SetWorldLocation(FVector(0, 0, 200.0));
		CapsuleBody->RegisterComponent();
		UBox3DCapsuleShapeComponent* CapsuleShape = NewObject<UBox3DCapsuleShapeComponent>(CapsuleActor);
		CapsuleShape->Radius = 25.0f;
		CapsuleShape->HalfHeight = 50.0f;
		CapsuleShape->AttachToComponent(CapsuleBody, FAttachmentTransformRules::KeepRelativeTransform);
		CapsuleShape->RegisterComponent();

		for (int32 i = 0; i < 240; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		bOk &= TestEqual(TEXT("Rest height == HalfHeight + Radius"), CapsuleBody->GetComponentLocation().Z, 75.0, 1.0);
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DInstancedBodiesFallTest, "Box3D.Components.InstancedBodiesFall", Box3DPhase1TestFlags)
bool FBox3DInstancedBodiesFallTest::RunTest(const FString& Parameters)
{
	// 100 instanced boxes in a 10x10 grid above a static slab: all must fall
	// (below their start Z) and settle above the slab top at Z=0.
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("Box3DInstancedTest"));
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if (!TestNotNull(TEXT("Subsystem"), Subsystem))
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			return false;
		}

		AActor* GroundActor = World->SpawnActor<AActor>();
		UBox3DBodyComponent* GroundBody = NewObject<UBox3DBodyComponent>(GroundActor);
		GroundActor->SetRootComponent(GroundBody);
		GroundBody->BodyType = EBox3DBodyType::Static;
		GroundBody->SetWorldLocation(FVector(0, 0, -50.0));
		GroundBody->RegisterComponent();
		UBox3DBoxShapeComponent* Slab = NewObject<UBox3DBoxShapeComponent>(GroundActor);
		Slab->HalfExtent = FVector(5000.0, 5000.0, 50.0);
		Slab->AttachToComponent(GroundBody, FAttachmentTransformRules::KeepRelativeTransform);
		Slab->RegisterComponent();

		AActor* InstancesActor = World->SpawnActor<AActor>();
		UBox3DInstancedBodiesComponent* Instances = NewObject<UBox3DInstancedBodiesComponent>(InstancesActor);
		InstancesActor->SetRootComponent(Instances);
		// Instances render nothing without a mesh but their transforms still
		// exist; assign an engine basic shape when it loads (nullrhi-safe).
		if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			Instances->SetStaticMesh(Cube);
		}
		Instances->RegisterComponent();

		constexpr int32 GridDim = 10;
		constexpr double StartZ = 300.0;
		TArray<FVector> StartLocations;
		for (int32 Y = 0; Y < GridDim; ++Y)
		{
			for (int32 X = 0; X < GridDim; ++X)
			{
				const FVector Location(X * 100.0 - 450.0, Y * 100.0 - 450.0, StartZ);
				const int32 Index = Instances->AddBox3DInstance(FTransform(Location), EBox3DShapeKind::Box, FVector(30.0, 30.0, 30.0));
				bOk &= TestEqual(TEXT("Instance index is sequential"), Index, StartLocations.Num());
				StartLocations.Add(Location);
			}
		}
		bOk &= TestEqual(TEXT("100 bodies created"), Instances->GetBox3DBodyCount(), 100);

		for (int32 i = 0; i < 240; ++i)
		{
			Subsystem->Tick(1.0f / 60.0f);
		}

		int32 FellCount = 0;
		int32 AboveSlabCount = 0;
		int32 MovedCount = 0;
		for (int32 Index = 0; Index < StartLocations.Num(); ++Index)
		{
			FTransform InstanceTransform;
			if (!Instances->GetInstanceTransform(Index, InstanceTransform, /*bWorldSpace*/ true))
			{
				continue;
			}
			const FVector Location = InstanceTransform.GetLocation();
			FellCount += Location.Z < StartZ - 100.0 ? 1 : 0;
			AboveSlabCount += Location.Z > 0.0 ? 1 : 0;
			MovedCount += !Location.Equals(StartLocations[Index], 1e-3) ? 1 : 0;
		}
		bOk &= TestEqual(TEXT("All instances fell below start"), FellCount, 100);
		bOk &= TestEqual(TEXT("All instances rest above the slab"), AboveSlabCount, 100);
		bOk &= TestEqual(TEXT("No instance left at its start pose"), MovedCount, 100);
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
