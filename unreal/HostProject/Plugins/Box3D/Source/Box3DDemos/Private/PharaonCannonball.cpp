// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonCannonball.h"
#include "PharaonMeshFit.h"

#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DSphereShapeComponent.h"
#include "Box3DWorldSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"

APharaonCannonball::APharaonCannonball()
{
	PrimaryActorTick.bCanEverTick = true;

	// Body is the root (Pharaon pattern): the round drives itself. Bullet flag
	// turns on continuous collision so 60 m/s of iron cannot pass through a
	// 28 cm skiff wall between steps.
	Body = CreateDefaultSubobject<UBox3DBodyComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->BodyType = EBox3DBodyType::Dynamic;
	Body->bIsBullet = true;

	Shot = CreateDefaultSubobject<UBox3DSphereShapeComponent>(TEXT("Shot"));
	Shot->SetupAttachment(Body);
	// Contact events on: the skiff's shatter check reads OUR class + momentum
	// from its own contact-begin stream, which needs both shapes flagged.
	Shot->bContactEvents = true;

	ShotMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShotMesh"));
	ShotMesh->SetupAttachment(Body);
	ShotMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShotMesh->SetGenerateOverlapEvents(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereFinder.Succeeded())
	{
		ShotMesh->SetStaticMesh(SphereFinder.Object);
	}

	// Showcase art (loads only where the pack exists; see PharaonMeshFit).
	ShotMeshOverride = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(
		TEXT("/Game/PharaonAssets/Meshes/Props/SM_Pirate_Cannon_Ball_00.SM_Pirate_Cannon_Ball_00")));

	ApplyShotSetup();
}

void APharaonCannonball::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyShotSetup();

	// Swap in the art-pack round if it exists here (never during construction of
	// the CDO — PharaonMeshFit refuses loads inside constructors).
	// VisualScale oversizes the RENDERED ball only (physics radius untouched):
	// a true-scale round shot is invisible at 60 m, which plays as "the cannons
	// never fired".
	PharaonMeshFit::ApplyFitted(ShotMesh, ShotMeshOverride, FVector(Radius * VisualScale), FVector::ZeroVector);
}

void APharaonCannonball::ApplyShotSetup()
{
	if (Shot)
	{
		Shot->Radius = Radius;
		Shot->Density = Density;
		Shot->Friction = 0.3f;
	}
	if (ShotMesh && ShotMesh->GetStaticMesh() != nullptr)
	{
		// Engine sphere is 100 cm across at scale 1. VisualScale oversizes the
		// RENDERED ball only (physics radius untouched) for readability at range.
		ShotMesh->SetRelativeScale3D(FVector(2.0f * Radius * VisualScale / 100.0f));
	}
}

void APharaonCannonball::BeginPlay()
{
	Super::BeginPlay();

	// Seed the pre-step momentum from the launch velocity (the first contact can
	// land before the first pre-step hook fires), then keep it fresh each step.
	MomentumIntoStep = ComputeMassKg() * float(Body ? Body->InitialLinearVelocity.Size() : 0.0);
	if (UWorld* World = GetWorld())
	{
		if (UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>())
		{
			PreStepHandle = Subsystem->OnPreStep.AddUObject(this, &APharaonCannonball::HandlePreStep);
		}
	}
}

void APharaonCannonball::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (PreStepHandle.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>())
			{
				Subsystem->OnPreStep.Remove(PreStepHandle);
			}
		}
		PreStepHandle.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

void APharaonCannonball::HandlePreStep(UBox3DWorldSubsystem& /*InSubsystem*/, int64 /*StepIndex*/)
{
	MomentumIntoStep = GetMomentum();
}

float APharaonCannonball::ComputeMassKg() const
{
	// Density kg/m^3 * sphere volume (cm^3 -> m^3).
	const double VolumeCm3 = (4.0 / 3.0) * PI * double(Radius) * double(Radius) * double(Radius);
	return float(double(Density) * VolumeCm3 * 1.0e-6);
}

float APharaonCannonball::GetMomentum() const
{
	if (Body && Body->HasValidBody())
	{
		return Body->GetBodyMass() * float(Body->GetLinearVelocity().Size());
	}
	return 0.0f;
}

void APharaonCannonball::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	LifeSeconds += DeltaSeconds;
	const bool bSunk = GetActorLocation().Z < double(WaterLevelZ) - double(DespawnDepthBelowWater);
	if (bSunk || LifeSeconds > MaxLifetimeSeconds)
	{
		Destroy();
	}
}
