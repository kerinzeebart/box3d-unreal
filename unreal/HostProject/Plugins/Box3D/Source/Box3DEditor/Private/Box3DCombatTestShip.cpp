// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DCombatTestShip.h"

#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DDebrisPoolComponent.h"
#include "Box3DFloodingComponent.h"

ABox3DCombatTestShip::ABox3DCombatTestShip()
{
	PrimaryActorTick.bCanEverTick = false;

	Body = CreateDefaultSubobject<UBox3DBodyComponent>(TEXT("Body"));
	// Dynamic (NOT kinematic) so the flooding component's added water weight is
	// felt; the buoyancy drag below keeps her anchored in place regardless.
	Body->BodyType = EBox3DBodyType::Dynamic;
	SetRootComponent(Body);

	Hull = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("Hull"));
	Hull->HalfExtent = HullHalfExtent;
	Hull->Density = HullDensity;
	// Incoming rounds must raise OnBox3DHit (hit events) and register as contacts.
	Hull->bEnableHitEvents = true;
	Hull->bContactEvents = true;
	Hull->SetupAttachment(Body);

	Buoyancy = CreateDefaultSubobject<UBox3DBuoyancyComponent>(TEXT("Buoyancy"));
	Buoyancy->SurfaceMode = EBox3DWaterSurfaceMode::AnalyticWaves;
	Buoyancy->WaterLevelZ = 0.0f;
	Buoyancy->FluidDensity = 1000.0f;
	// One buoyancy sample per flooding compartment (3x2 over the default 3x2
	// CompartmentGrid). The default 2x2 grid would leave the mid-length
	// compartments (where amidships breaches land) without a sample, and the
	// flooding component warns loudly when a compartment contains no sample.
	Buoyancy->AutoSampleGrid = FIntPoint(3, 2);
	// Heavy drag anchors the hull: she settles and lists but does not drift/bob away.
	Buoyancy->LinearDragCoefficient = 100000.0f;
	Buoyancy->AngularDragCoefficient = 1000000.0f;

	Flooding = CreateDefaultSubobject<UBox3DFloodingComponent>(TEXT("Flooding"));
	Flooding->CompartmentGrid = FIntPoint(3, 2);

	Debris = CreateDefaultSubobject<UBox3DDebrisPoolComponent>(TEXT("Debris"));
}

void ABox3DCombatTestShip::BeginPlay()
{
	Super::BeginPlay();

	// Push per-instance editor overrides onto the shape before the first sim step
	// creates the Box3D body/shapes (shape creation is deferred to the subsystem's
	// first pre-step, so setting these here is in time).
	if (Hull)
	{
		Hull->HalfExtent = HullHalfExtent;
		Hull->Density = HullDensity;
	}

	if (Body)
	{
		Body->OnBox3DHit.AddDynamic(this, &ABox3DCombatTestShip::HandleHullHit);
	}
}

int32 ABox3DCombatTestShip::SpeedToTier(float ApproachSpeedCmS)
{
	if (ApproachSpeedCmS >= 4000.0f) { return 3; }
	if (ApproachSpeedCmS >= 2000.0f) { return 2; }
	if (ApproachSpeedCmS >= 800.0f) { return 1; }
	return 0; // below the breach floor: harmless bump
}

void ABox3DCombatTestShip::TierToBreach(int32 Tier, float& OutHoleAreaCm2, int32& OutDebrisCount)
{
	switch (Tier)
	{
	case 3: OutHoleAreaCm2 = 1200.0f; OutDebrisCount = 12; break;
	case 2: OutHoleAreaCm2 = 500.0f;  OutDebrisCount = 8;  break;
	case 1:
	default: OutHoleAreaCm2 = 150.0f; OutDebrisCount = 4;  break;
	}
}

void ABox3DCombatTestShip::BreachAmidships(int32 Tier)
{
	const int32 ClampedTier = FMath::Clamp(Tier, 1, 3);
	float HoleAreaCm2 = 0.0f;
	int32 DebrisCount = 0;
	TierToBreach(ClampedTier, HoleAreaCm2, DebrisCount);

	// Mid-length (X=0), a starboard beam compartment (+Y), just below the waterline
	// (local -Z): with the flat surface at Z=0 and the hull floating near it, this
	// hole sits under water so the compartment actually takes on water.
	const FVector LocalPoint(0.0, HullHalfExtent.Y * 0.5, -HullHalfExtent.Z * 0.6);

	if (Flooding)
	{
		Flooding->AddBreach(LocalPoint, HoleAreaCm2);
	}
	if (Debris && Body)
	{
		const FVector WorldPoint = Body->GetComponentTransform().TransformPosition(LocalPoint);
		// Outboard (starboard) normal; a modest inherited velocity so the splinters
		// visibly scatter even for a scripted panel breach.
		const FVector Normal = Body->GetRightVector().GetSafeNormal();
		Debris->SpawnBurst(WorldPoint, Normal, Normal * 500.0, DebrisCount);
	}
}

void ABox3DCombatTestShip::HandleHullHit(AActor* OtherActor, FVector ImpactPoint, FVector ImpactNormal, float ApproachSpeedCmS)
{
	const int32 Tier = SpeedToTier(ApproachSpeedCmS);
	if (Tier == 0)
	{
		return;
	}

	float HoleAreaCm2 = 0.0f;
	int32 DebrisCount = 0;
	TierToBreach(Tier, HoleAreaCm2, DebrisCount);

	if (Flooding && Body)
	{
		const FVector LocalPoint = Body->GetComponentTransform().InverseTransformPosition(ImpactPoint);
		Flooding->AddBreach(LocalPoint, HoleAreaCm2);
	}

	FVector InheritedVelCmS = FVector::ZeroVector;
	if (OtherActor)
	{
		if (const UBox3DBodyComponent* OtherBody = OtherActor->FindComponentByClass<UBox3DBodyComponent>())
		{
			if (OtherBody->HasValidBody())
			{
				InheritedVelCmS = OtherBody->GetLinearVelocity();
			}
		}
	}
	if (Debris)
	{
		Debris->SpawnBurst(ImpactPoint, ImpactNormal, InheritedVelCmS, DebrisCount);
	}
}
