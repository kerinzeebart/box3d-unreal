// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "PharaonEnemyShip.h"
#include "PharaonHullArmorComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

static constexpr EAutomationTestFlags PharaonHullArmorTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	int32 CountFace(
		const TArray<FPharaonArmorPanelDefinition>& Layout, EPharaonArmorFace Face)
	{
		int32 Count = 0;
		for (const FPharaonArmorPanelDefinition& Panel : Layout)
		{
			Count += Panel.Face == Face ? 1 : 0;
		}
		return Count;
	}

	int32 CountUpper(const TArray<FPharaonArmorPanelDefinition>& Layout, bool bUpper)
	{
		int32 Count = 0;
		for (const FPharaonArmorPanelDefinition& Panel : Layout)
		{
			Count += Panel.bUpper == bUpper ? 1 : 0;
		}
		return Count;
	}

	UWorld* MakeArmorPlayWorld(const TCHAR* Name)
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(Name));
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		World->GetWorldSettings()->NotifyMatchStarted();
		return World;
	}

	void TearDownArmorWorld(UWorld* World)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}

	APharaonEnemyShip* SpawnArmorEnemy(UWorld* World)
	{
		const FTransform Transform = FTransform::Identity;
		APharaonEnemyShip* Enemy = World->SpawnActorDeferred<APharaonEnemyShip>(
			APharaonEnemyShip::StaticClass(), Transform);
		if (Enemy)
		{
			Enemy->FinishSpawning(Transform);
		}
		return Enemy;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonHullArmorInitializationTest,
	"Box3D.Pharaon.HullArmor.Initialization", PharaonHullArmorTestFlags)

bool FPharaonHullArmorInitializationTest::RunTest(const FString& Parameters)
{
	UWorld* World = MakeArmorPlayWorld(TEXT("PharaonHullArmorInitialization"));
	APharaonEnemyShip* Enemy = SpawnArmorEnemy(World);
	if (!TestNotNull(TEXT("Enemy"), Enemy))
	{
		TearDownArmorWorld(World);
		return false;
	}

	TestNotNull(TEXT("Armor component"), Enemy->HullArmor.Get());
	if (Enemy->HullArmor)
	{
		TestEqual(TEXT("Attached armor panels"), Enemy->HullArmor->GetAttachedPanelCount(), 24);
		TestEqual(TEXT("No detached armor"), Enemy->HullArmor->GetDetachedPanelCount(), 0);
		for (int32 Index = 0; Index < 24; ++Index)
		{
			UStaticMeshComponent* Visual = Enemy->HullArmor->GetAttachedVisual(Index);
			TestNotNull(*FString::Printf(TEXT("Panel %d visual"), Index), Visual);
			if (Visual)
			{
				TestFalse(TEXT("Attached panel has no collision"),
					Visual->GetCollisionEnabled() != ECollisionEnabled::NoCollision);
			}
		}
	}
	TearDownArmorWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonHullArmorLayoutTest,
	"Box3D.Pharaon.HullArmor.Layout", PharaonHullArmorTestFlags)

bool FPharaonHullArmorLayoutTest::RunTest(const FString& Parameters)
{
	const TArray<FPharaonArmorPanelDefinition> Layout =
		UPharaonHullArmorComponent::BuildPanelLayout(FVector(1800.0, 500.0, 300.0));

	TestEqual(TEXT("Twenty-four panels"), Layout.Num(), 24);
	TestEqual(TEXT("Port count"), CountFace(Layout, EPharaonArmorFace::Port), 8);
	TestEqual(TEXT("Starboard count"), CountFace(Layout, EPharaonArmorFace::Starboard), 8);
	TestEqual(TEXT("Bow count"), CountFace(Layout, EPharaonArmorFace::Bow), 4);
	TestEqual(TEXT("Stern count"), CountFace(Layout, EPharaonArmorFace::Stern), 4);
	TestEqual(TEXT("Upper count"), CountUpper(Layout, true), 12);
	TestEqual(TEXT("Lower count"), CountUpper(Layout, false), 12);
	TestTrue(TEXT("Port occupies first index range"),
		Layout[0].Face == EPharaonArmorFace::Port &&
		Layout[7].Face == EPharaonArmorFace::Port);
	TestTrue(TEXT("Starboard occupies second index range"),
		Layout[8].Face == EPharaonArmorFace::Starboard &&
		Layout[15].Face == EPharaonArmorFace::Starboard);
	TestTrue(TEXT("Bow occupies third index range"),
		Layout[16].Face == EPharaonArmorFace::Bow &&
		Layout[19].Face == EPharaonArmorFace::Bow);
	TestTrue(TEXT("Stern occupies final index range"),
		Layout[20].Face == EPharaonArmorFace::Stern &&
		Layout[23].Face == EPharaonArmorFace::Stern);
	TestTrue(TEXT("First side panel location"),
		Layout[0].LocalTransform.GetLocation().Equals(FVector(-1350.0, -500.0, -150.0)));
	TestTrue(TEXT("Side panel uses six-percent gap"),
		Layout[0].HalfExtentCm.Equals(FVector(423.0, 12.0, 141.0)));
	TestTrue(TEXT("First bow panel location"),
		Layout[16].LocalTransform.GetLocation().Equals(FVector(1800.0, -250.0, -150.0)));
	TestTrue(TEXT("End panel uses six-percent gap"),
		Layout[16].HalfExtentCm.Equals(FVector(12.0, 235.0, 141.0)));

	for (int32 Index = 0; Index < Layout.Num(); ++Index)
	{
		TestEqual(TEXT("Panel index matches stable array order"), Layout[Index].Index, Index);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonHullArmorSelectionTest,
	"Box3D.Pharaon.HullArmor.Selection", PharaonHullArmorTestFlags)

bool FPharaonHullArmorSelectionTest::RunTest(const FString& Parameters)
{
	const TArray<FPharaonArmorPanelDefinition> Layout =
		UPharaonHullArmorComponent::BuildPanelLayout(FVector(1800.0, 500.0, 300.0));
	TArray<int32> Health;
	for (const FPharaonArmorPanelDefinition& Panel : Layout)
	{
		Health.Add(Panel.bUpper ? 1 : 2);
	}

	const TArray<int32> Selected = UPharaonHullArmorComponent::SelectNearestPanels(
		Layout, Health, Layout[5].LocalTransform.GetLocation(), 3);
	TestEqual(TEXT("Three selected"), Selected.Num(), 3);
	TestEqual(TEXT("Exact nearest first"), Selected[0], 5);

	Health[5] = 0;
	const TArray<int32> WithoutReleased = UPharaonHullArmorComponent::SelectNearestPanels(
		Layout, Health, Layout[5].LocalTransform.GetLocation(), 5);
	TestEqual(TEXT("Selection clamps to three"), WithoutReleased.Num(), 3);
	TestNotEqual(TEXT("Released panel is filtered"), WithoutReleased[0], 5);

	TArray<FPharaonArmorPanelDefinition> TiedLayout;
	TiedLayout.AddDefaulted(2);
	TiedLayout[0].Index = 9;
	TiedLayout[0].LocalTransform.SetLocation(FVector(10.0, 0.0, 0.0));
	TiedLayout[1].Index = 3;
	TiedLayout[1].LocalTransform.SetLocation(FVector(-10.0, 0.0, 0.0));
	const TArray<int32> TiedSelection = UPharaonHullArmorComponent::SelectNearestPanels(
		TiedLayout, {1, 1}, FVector::ZeroVector, 2);
	TestEqual(TEXT("Equal distance sorts by panel index"), TiedSelection[0], 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPharaonHullArmorDurabilityTest,
	"Box3D.Pharaon.HullArmor.Durability", PharaonHullArmorTestFlags)

bool FPharaonHullArmorDurabilityTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Light tier damage"), UPharaonHullArmorComponent::GetDamageForTier(1), 1);
	TestEqual(TEXT("Medium tier damage"), UPharaonHullArmorComponent::GetDamageForTier(2), 1);
	TestEqual(TEXT("Heavy tier damage"), UPharaonHullArmorComponent::GetDamageForTier(3), 2);

	int32 UpperHealth = 1;
	TestTrue(TEXT("Upper releases on light hit"),
		UPharaonHullArmorComponent::ApplyPanelDamage(UpperHealth, 1));
	int32 LowerHealth = 2;
	TestFalse(TEXT("Lower loosens on first light hit"),
		UPharaonHullArmorComponent::ApplyPanelDamage(LowerHealth, 1));
	TestEqual(TEXT("Lower has one health"), LowerHealth, 1);
	TestTrue(TEXT("Lower releases on second light hit"),
		UPharaonHullArmorComponent::ApplyPanelDamage(LowerHealth, 1));
	LowerHealth = 2;
	TestTrue(TEXT("Heavy hit releases lower immediately"),
		UPharaonHullArmorComponent::ApplyPanelDamage(LowerHealth, 2));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
