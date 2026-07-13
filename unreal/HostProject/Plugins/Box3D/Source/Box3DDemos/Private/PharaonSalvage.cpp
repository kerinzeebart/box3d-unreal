// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonSalvage.h"
#include "PharaonLog.h"
#include "PharaonMeshFit.h"
#include "PharaonResourceComponent.h"
#include "PharaonShipPawn.h"

#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"

APharaonSalvage::APharaonSalvage()
{
	PrimaryActorTick.bCanEverTick = true;

	Body = CreateDefaultSubobject<UBox3DBodyComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->BodyType = EBox3DBodyType::Dynamic;
	Body->bEnableSleep = true;

	Cask = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("Cask"));
	Cask->SetupAttachment(Body);

	CaskMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CaskMesh"));
	CaskMesh->SetupAttachment(Body);
	CaskMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CaskMesh->SetGenerateOverlapEvents(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded())
	{
		CaskMesh->SetStaticMesh(CylinderFinder.Object);
	}

	Buoyancy = CreateDefaultSubobject<UBox3DBuoyancyComponent>(TEXT("Buoyancy"));

	// Showcase art (loads only where the pack exists; see PharaonMeshFit).
	CaskMeshOverride = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(
		TEXT("/Game/PharaonAssets/Meshes/Props/SM_Pirate_Barrel_00.SM_Pirate_Barrel_00")));

	ApplyCaskSetup();
}

void APharaonSalvage::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyCaskSetup();
	PharaonMeshFit::ApplyFitted(CaskMesh, CaskMeshOverride, CaskHalfExtent, FVector::ZeroVector);
}

void APharaonSalvage::ApplyCaskSetup()
{
	if (Cask)
	{
		Cask->HalfExtent = CaskHalfExtent;
		Cask->Density = CaskDensity;
		Cask->Friction = 0.5f;
	}
	if (CaskMesh && CaskMesh->GetStaticMesh() != nullptr)
	{
		// Engine cylinder is 100 cm across / 100 cm tall at scale 1.
		CaskMesh->SetRelativeScale3D(CaskHalfExtent * 2.0 / 100.0);
	}
}

void APharaonSalvage::ConfigureBuoyancy()
{
	if (!Buoyancy)
	{
		return;
	}
	// WaterBody mode auto-binds to the level's water actor so the cask rides the
	// rendered swell; with no water body (CI, bare maps) it falls back to the
	// analytic flat plane at WaterLevelZ.
	Buoyancy->SurfaceMode = EBox3DWaterSurfaceMode::WaterBody;
	Buoyancy->WaterLevelZ = WaterLevelZ;
	Buoyancy->FluidDensity = FluidDensity;
	// A cask/pickup is axisymmetric and does not need hull-style pontoons. Four
	// off-centre samples make their point-drag torque fight the explicit angular
	// drag on this small-inertia body, which can reverse yaw every fixed step and
	// look like left/right shaking. A centred sample preserves bobbing and linear
	// water drag; AngularDragCoefficient still settles all rotation smoothly.
	Buoyancy->AutoSampleGrid = FIntPoint(1, 1);
	Buoyancy->LinearDragCoefficient = 2000.0f;
	Buoyancy->AngularDragCoefficient = 800.0f;
}

void APharaonSalvage::BeginPlay()
{
	Super::BeginPlay();
	ApplyCaskSetup();
	ConfigureBuoyancy();
	// Re-fit after ApplyCaskSetup: its placeholder rescale must not stick to a
	// fitted art mesh (last writer wins, and the fit is idempotent).
	PharaonMeshFit::ApplyFitted(CaskMesh, CaskMeshOverride, CaskHalfExtent, FVector::ZeroVector);

	if (!TargetShip)
	{
		if (UWorld* World = GetWorld())
		{
			TActorIterator<APharaonShipPawn> It(World);
			if (It)
			{
				TargetShip = *It;
			}
		}
	}
}

void APharaonSalvage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateSalvage(DeltaSeconds);
}

void APharaonSalvage::UpdateSalvage(float DeltaSeconds)
{
	LifeSeconds += DeltaSeconds;
	if (LifeSeconds > MaxLifetimeSeconds)
	{
		UE_LOG(LogPharaon, Log, TEXT("SALVAGE LOST TO THE CURRENT - CASK DRIFTED AWAY"));
		Destroy();
		return;
	}

	if (!TargetShip)
	{
		return;
	}
	const double Dist = FVector::Dist2D(TargetShip->GetActorLocation(), GetActorLocation());
	if (Dist <= double(CollectRadius))
	{
		Collect();
	}
}

void APharaonSalvage::Collect()
{
	int32 NewAmmo = -1;
	if (TargetShip)
	{
		if (UPharaonResourceComponent* Res = TargetShip->Resources)
		{
			Res->SetAmmo(Res->GetAmmo() + AmmoValue); // clamps to capacity
			NewAmmo = Res->GetAmmo();
		}
		TargetShip->RepairHull(HullRepairAmount);
	}

	UE_LOG(LogPharaon, Log,
		TEXT("SALVAGE SECURED - POWDER AND TIMBER CRANED ABOARD (+%d ROUNDS, MAGAZINE %d)"),
		AmmoValue, NewAmmo);
	Destroy();
}
