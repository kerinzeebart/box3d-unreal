// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonResourceComponent.h"
#include "PharaonLog.h"
#include "PharaonShipPawn.h"

#include "Box3DBodyComponent.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"

UPharaonResourceComponent::UPharaonResourceComponent()
{
	// No ticking of our own: the chopper pawn drives UpdateResources() from its
	// own fixed-step flight update so fuel and flight stay in lockstep.
	PrimaryComponentTick.bCanEverTick = false;
}

void UPharaonResourceComponent::BeginPlay()
{
	Super::BeginPlay();

	Fuel = FuelCapacity;
	Ammo = AmmoCapacity;

	// Auto-locate the Monte Cristo if a designer didn't wire one.
	if (!HomeShip)
	{
		if (UWorld* World = GetWorld())
		{
			TActorIterator<APharaonShipPawn> It(World);
			if (It)
			{
				HomeShip = *It;
			}
		}
	}

	// Latch onto the chopper body's contact stream for helipad landing detection.
	if (UBox3DBodyComponent* Body = GetOwnerBody())
	{
		Body->OnBox3DContactBegin.AddDynamic(this, &UPharaonResourceComponent::HandleContactBegin);
		Body->OnBox3DContactEnd.AddDynamic(this, &UPharaonResourceComponent::HandleContactEnd);
	}
}

UBox3DBodyComponent* UPharaonResourceComponent::GetOwnerBody() const
{
	AActor* Owner = GetOwner();
	return Owner ? Owner->FindComponentByClass<UBox3DBodyComponent>() : nullptr;
}

bool UPharaonResourceComponent::IsLanded() const
{
	return HelipadContactCount > 0 || IsProximityLanded();
}

bool UPharaonResourceComponent::IsProximityLanded() const
{
	APharaonShipPawn* Ship = Cast<APharaonShipPawn>(HomeShip);
	AActor* Owner = GetOwner();
	if (!Ship || !Owner)
	{
		return false;
	}
	const FVector Pad = Ship->GetHelipadWorldLocation();
	if (FVector::Dist(Owner->GetActorLocation(), Pad) > HelipadRefuelRadius)
	{
		return false;
	}
	// A settled bird: our speed relative to the (possibly under-way) ship is low.
	FVector RelVel = FVector::ZeroVector;
	if (UBox3DBodyComponent* Body = GetOwnerBody())
	{
		RelVel = Body->GetLinearVelocity();
	}
	if (Ship->Body)
	{
		RelVel -= Ship->Body->GetLinearVelocity();
	}
	return RelVel.Size() <= HelipadRefuelMaxRelSpeed;
}

void UPharaonResourceComponent::UpdateResources(float DeltaSeconds, float CollectiveMagnitude)
{
	if (DeltaSeconds <= 0.0f)
	{
		return;
	}
	const bool bLanded = IsLanded();

	if (bLanded)
	{
		// On the pad: top off fuel and restock ammo.
		if (Fuel < FuelCapacity)
		{
			Fuel = FMath::Min(FuelCapacity, Fuel + FuelRefillPerSecond * DeltaSeconds);
		}
		if (Ammo < AmmoCapacity)
		{
			RestockRemainder += AmmoRestockPerSecond * DeltaSeconds;
			const int32 Whole = FMath::FloorToInt(RestockRemainder);
			if (Whole > 0)
			{
				Ammo = FMath::Min(AmmoCapacity, Ammo + Whole);
				RestockRemainder -= Whole;
				if (Ammo > 0)
				{
					bAmmoDryFired = false;
				}
			}
		}
		// Re-arm the warnings once we're comfortably fuelled again.
		if (Fuel > LowFuelFraction * FuelCapacity)
		{
			bFuelLowFired = false;
		}
		if (Fuel > 0.0f)
		{
			bFuelEmptyFired = false;
		}
		return;
	}

	// Airborne: burn. Collective surcharge makes a hard climb thirstier.
	const float Burn = (FuelBurnPerSecond + CollectiveFuelBurn * FMath::Clamp(CollectiveMagnitude, 0.0f, 1.0f)) * DeltaSeconds;
	Fuel = FMath::Max(0.0f, Fuel - Burn);

	if (!bFuelLowFired && Fuel <= LowFuelFraction * FuelCapacity && Fuel > 0.0f)
	{
		bFuelLowFired = true;
		UE_LOG(LogPharaon, Warning,
			TEXT("PHARAON-1 BINGO FUEL - RTB: %.0f%% REMAINING, RETURN TO THE MONTE CRISTO"), GetFuelFraction() * 100.0f);
		OnFuelLow.Broadcast();
	}
	if (!bFuelEmptyFired && Fuel <= 0.0f)
	{
		bFuelEmptyFired = true;
		UE_LOG(LogPharaon, Warning,
			TEXT("PHARAON-1 FUEL STARVATION - THRUST AUTHORITY CUT TO %.0f%%, AUTOROTATING DOWN"),
			FuelEmptyThrustFraction * 100.0f);
		OnFuelEmpty.Broadcast();
	}
}

float UPharaonResourceComponent::GetThrustAuthorityScale() const
{
	return Fuel > 0.0f ? 1.0f : FuelEmptyThrustFraction;
}

bool UPharaonResourceComponent::TryConsumeAmmo(int32 Rounds)
{
	if (Rounds <= 0)
	{
		return true;
	}
	if (bInfiniteAmmo)
	{
		return true;
	}
	if (Ammo < Rounds)
	{
		if (!bAmmoDryFired)
		{
			bAmmoDryFired = true;
			UE_LOG(LogPharaon, Warning, TEXT("PHARAON-1 GUNS DRY - NO ROUNDS ABOARD, RTB TO REARM"));
		}
		return false;
	}
	Ammo -= Rounds;
	return true;
}

void UPharaonResourceComponent::SetFuel(float NewFuel)
{
	Fuel = FMath::Clamp(NewFuel, 0.0f, FuelCapacity);
	if (Fuel > LowFuelFraction * FuelCapacity)
	{
		bFuelLowFired = false;
	}
	if (Fuel > 0.0f)
	{
		bFuelEmptyFired = false;
	}
}

void UPharaonResourceComponent::SetAmmo(int32 NewAmmo)
{
	Ammo = FMath::Clamp(NewAmmo, 0, AmmoCapacity);
	if (Ammo > 0)
	{
		bAmmoDryFired = false;
	}
}

void UPharaonResourceComponent::SetHelipadContact(bool bInContact)
{
	if (bInContact)
	{
		++HelipadContactCount;
	}
	else
	{
		HelipadContactCount = FMath::Max(0, HelipadContactCount - 1);
	}
}

void UPharaonResourceComponent::HandleContactBegin(AActor* OtherActor, USceneComponent* /*OtherComponent*/)
{
	// Only the Monte Cristo's deck counts as a landing.
	if (OtherActor && OtherActor == HomeShip)
	{
		SetHelipadContact(true);
		UE_LOG(LogPharaon, Log, TEXT("PHARAON-1 WHEELS DOWN ON THE MONTE CRISTO - REFUEL/REARM UNDER WAY"));
	}
}

void UPharaonResourceComponent::HandleContactEnd(AActor* OtherActor, USceneComponent* /*OtherComponent*/)
{
	if (OtherActor && OtherActor == HomeShip)
	{
		SetHelipadContact(false);
	}
}
