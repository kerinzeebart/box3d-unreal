// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DEditorFunctionLibrary.h"

#include "Box3DCombatTestShip.h"
#include "Box3DDebrisPoolComponent.h"
#include "Box3DFloodingComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h" // TActorIterator

AActor* UBox3DEditorFunctionLibrary::SpawnCombatTestShip(UObject* WorldContextObject, FVector Location)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return nullptr;
	}

	FActorSpawnParameters SpawnParams;
	// Drop it exactly where asked even if it briefly overlaps something.
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ABox3DCombatTestShip>(Location, FRotator::ZeroRotator, SpawnParams);
}

bool UBox3DEditorFunctionLibrary::BreachTestShipAmidships(AActor* TestShip, int32 Tier)
{
	ABox3DCombatTestShip* Ship = Cast<ABox3DCombatTestShip>(TestShip);
	if (!Ship)
	{
		return false;
	}
	Ship->BreachAmidships(Tier);
	return true;
}

bool UBox3DEditorFunctionLibrary::GetCombatStats(UObject* WorldContextObject, FBox3DCombatStats& Out)
{
	Out = FBox3DCombatStats();

	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return false;
	}

	// Scope: the FIRST test hull in the world. The combat panel spawns a single test
	// hull, so a first-match read is the intended contract; multiple hulls report only
	// the first found.
	TActorIterator<ABox3DCombatTestShip> It(World);
	if (!It)
	{
		return false;
	}
	const ABox3DCombatTestShip* Ship = *It;

	if (const UBox3DDebrisPoolComponent* DebrisPool = Ship->GetDebris())
	{
		Out.DebrisActive = DebrisPool->GetActiveCount();
		Out.DebrisPoolSize = DebrisPool->GetPoolActorCount();
	}

	if (const UBox3DFloodingComponent* FloodingComp = Ship->GetFlooding())
	{
		const int32 NumCompartments = FMath::Max(1, FloodingComp->CompartmentGrid.X * FloodingComp->CompartmentGrid.Y);
		Out.CompartmentFills.Reset(NumCompartments);
		for (int32 i = 0; i < NumCompartments; ++i)
		{
			Out.CompartmentFills.Add(FloodingComp->GetCompartmentFill(i));
		}
	}

	return true;
}
