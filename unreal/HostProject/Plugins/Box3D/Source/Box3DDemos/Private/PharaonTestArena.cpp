// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonTestArena.h"
#include "PharaonGameMode.h"
#include "PharaonLog.h"
#include "PharaonShipPawn.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DGerstnerWave.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"

APharaonTestArena::APharaonTestArena()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		CubeMesh = CubeFinder.Object;
	}
}

void APharaonTestArena::BeginPlay()
{
	Super::BeginPlay();

	const FVector Origin = GetActorLocation();

	// --- Land: static ground slab on the X<0 side, top surface at the actor Z --
	SpawnBox(Origin + FVector(-2000.0, 0.0, -50.0), FVector(2000.0, 4000.0, 50.0),
		/*bStatic*/ true, /*Density*/ 1000.0f);

	// --- Land cargo: a crate resting on the slab, ready to be delivered to ------
	SpawnBox(Origin + FVector(-1500.0, 0.0, 60.0), FVector(40.0, 40.0, 40.0),
		/*bStatic*/ false, /*Density*/ 500.0f);

	// --- Water zone (no ground) at X>500: buoyant raft + two floating crates ----
	if (ABox3DBodyActor* Raft = SpawnBox(Origin + FVector(2000.0, 0.0, WaterLevelZ + 20.0),
		FVector(300.0, 300.0, 40.0), /*bStatic*/ false, /*Density*/ 300.0f))
	{
		MakeBuoyant(Raft);
	}
	if (ABox3DBodyActor* CrateA = SpawnBox(Origin + FVector(1700.0, 250.0, WaterLevelZ + 40.0),
		FVector(45.0, 45.0, 45.0), /*bStatic*/ false, /*Density*/ 400.0f))
	{
		MakeBuoyant(CrateA);
	}
	if (ABox3DBodyActor* CrateB = SpawnBox(Origin + FVector(2300.0, -250.0, WaterLevelZ + 40.0),
		FVector(45.0, 45.0, 45.0), /*bStatic*/ false, /*Density*/ 400.0f))
	{
		MakeBuoyant(CrateB);
	}

	// --- The player-sailable ship, on the water zone, loaded with deck cargo ----
	if (bSpawnShip)
	{
		if (UWorld* World = GetWorld())
		{
			const FVector ShipCenter = Origin + FVector(2000.0, 0.0, WaterLevelZ + 100.0);
			const FTransform ShipXf(FQuat::Identity, ShipCenter);
			APharaonShipPawn* Ship = World->SpawnActorDeferred<APharaonShipPawn>(
				APharaonShipPawn::StaticClass(), ShipXf);
			if (Ship)
			{
				Ship->WaterLevelZ = Origin.Z + WaterLevelZ;
				Ship->FluidDensity = FluidDensity;
				Ship->FinishSpawning(ShipXf);
				const int32 Lashed = Ship->SpawnDeckCargo(ShipDeckCargoCount);
				UE_LOG(LogPharaon, Log,
					TEXT("MONTE CRISTO OPS: PHARAON ON STATION - %d CRATES ON DECK, SAILS READY"), Lashed);

				// --- Arm the defense loop (opt-in) ---------------------------
				if (bSpawnGameLoop)
				{
					APharaonGameMode* Director = World->SpawnActor<APharaonGameMode>(APharaonGameMode::StaticClass());
					if (Director)
					{
						Director->BeginMission(Ship);
						UE_LOG(LogPharaon, Log,
							TEXT("MONTE CRISTO OPS: DEFENSE LOOP ARMED - HOSTILE WAVES INBOUND"));
					}
				}
			}
		}
	}

	UE_LOG(LogPharaon, Log,
		TEXT("MONTE CRISTO OPS: ARENA ARMED - LAND SLAB + 1 CRATE ASHORE, WATER ZONE AFLOAT WITH RAFT + 2 CARGO CRATES"));
}

ABox3DBodyActor* APharaonTestArena::SpawnBox(const FVector& WorldCenter, const FVector& HalfExtentCm,
	bool bStatic, float Density, float Friction)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	const FTransform Transform(FQuat::Identity, WorldCenter);
	ABox3DBodyActor* Actor = World->SpawnActorDeferred<ABox3DBodyActor>(ABox3DBodyActor::StaticClass(), Transform);
	if (!Actor)
	{
		return nullptr;
	}

	Actor->GetBodyComponent()->BodyType = bStatic ? EBox3DBodyType::Static : EBox3DBodyType::Dynamic;

	if (CubeMesh)
	{
		Actor->GetMeshComponent()->SetStaticMesh(CubeMesh);
	}
	Actor->GetMeshComponent()->SetRelativeScale3D(HalfExtentCm * 2.0 / 100.0);

	UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Actor);
	Shape->HalfExtent = HalfExtentCm;
	Shape->Density = Density;
	Shape->Friction = Friction;
	Shape->AttachToComponent(Actor->GetBodyComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Shape->RegisterComponent();

	Actor->FinishSpawning(Transform);
	return Actor;
}

void APharaonTestArena::MakeBuoyant(ABox3DBodyActor* Actor)
{
	if (!Actor)
	{
		return;
	}
	UBox3DBuoyancyComponent* Buoyancy = NewObject<UBox3DBuoyancyComponent>(Actor);
	Buoyancy->WaterLevelZ = GetActorLocation().Z + WaterLevelZ;
	Buoyancy->FluidDensity = FluidDensity;

	FBox3DGerstnerWave Wave;
	Wave.Amplitude = 15.0f;
	Wave.Wavelength = 1000.0f;
	Wave.DirectionDegrees = 20.0f;
	Wave.Steepness = 0.4f;
	Buoyancy->Waves.Add(Wave);

	Buoyancy->RegisterComponent();
}
