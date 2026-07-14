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
#include "Misc/PackageName.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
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
	SplashActorClass = TSoftClassPtr<AActor>(FSoftObjectPath(
		TEXT("/Game/CartoonWaterShader/Blueprints/CartoonWaterBlueprints/BP_WaterRipple_Ocean.BP_WaterRipple_Ocean_C")));

	// Showcase impact burst: the gallery's large explosion, pack-gated like the
	// splash above (resolves to null wherever NiagaraExamples is absent).
	ImpactExplosionFX = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(
		TEXT("/Game/NiagaraExamples/FX_Explosions/NS_Explosion.NS_Explosion")));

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

	// Resolve the optional showcase effect once, before the round reaches water.
	// Package probing avoids missing-asset warnings in HostProject/CI.
	if (!SplashActorClass.IsNull())
	{
		const FString PackageName = SplashActorClass.ToSoftObjectPath().GetLongPackageName();
		if (!PackageName.IsEmpty() && FPackageName::DoesPackageExist(PackageName))
		{
			ResolvedSplashClass = SplashActorClass.LoadSynchronous();
		}
	}

	// Same pack-gated resolve for the impact explosion (null where the pack is absent).
	if (!ImpactExplosionFX.IsNull())
	{
		const FString PackageName = ImpactExplosionFX.ToSoftObjectPath().GetLongPackageName();
		if (!PackageName.IsEmpty() && FPackageName::DoesPackageExist(PackageName))
		{
			ResolvedImpactFX = ImpactExplosionFX.LoadSynchronous();
		}
	}
	bWasAboveWater = GetActorLocation().Z > GetCurrentWaterSurfaceZ();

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
	UnbindStructuralRetirement();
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

bool APharaonCannonball::TryClaimStructuralImpact()
{
	if (bStructuralImpactClaimed)
	{
		return false;
	}
	bStructuralImpactClaimed = true;
	return true;
}

void APharaonCannonball::RetireAfterStructuralImpact()
{
	if (bStructuralRetirementScheduled)
	{
		return;
	}
	bStructuralRetirementScheduled = true;

	// Cosmetic burst at the strike point. Fires exactly once — a round claims a
	// single structural impact — and before retirement, while GetActorLocation()
	// still reads the hull contact point.
	SpawnImpactExplosion();

	if (UWorld* World = GetWorld())
	{
		if (UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>())
		{
			StructuralRetirementHandle = Subsystem->OnPostStep.AddUObject(
				this, &APharaonCannonball::HandleStructuralRetirement);
			return;
		}
	}

	// Tests/tools can invoke structural routing in a world without a Box3D
	// subsystem. There is no fixed-step event batch to preserve in that case.
	Destroy();
}

void APharaonCannonball::HandleStructuralRetirement(
	UBox3DWorldSubsystem& InSubsystem, int64 /*StepIndex*/)
{
	if (StructuralRetirementHandle.IsValid())
	{
		InSubsystem.OnPostStep.Remove(StructuralRetirementHandle);
		StructuralRetirementHandle.Reset();
	}
	Destroy();
}

void APharaonCannonball::UnbindStructuralRetirement()
{
	if (!StructuralRetirementHandle.IsValid())
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		if (UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>())
		{
			Subsystem->OnPostStep.Remove(StructuralRetirementHandle);
		}
	}
	StructuralRetirementHandle.Reset();
}

double APharaonCannonball::GetCurrentWaterSurfaceZ() const
{
	float SimTime = 0.0f;
	if (const UWorld* World = GetWorld())
	{
		if (const UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>())
		{
			SimTime = static_cast<float>(Subsystem->GetSimTimeSeconds());
		}
	}
	return WaterSurfaceProvider
		? WaterSurfaceProvider(GetActorLocation(), SimTime)
		: static_cast<double>(WaterLevelZ);
}

void APharaonCannonball::SpawnWaterSplash(double SurfaceZ)
{
	UWorld* World = GetWorld();
	if (!World || !ResolvedSplashClass)
	{
		return;
	}
	FVector SplashLocation = GetActorLocation();
	SplashLocation.Z = SurfaceZ + 2.0;
	if (AActor* Splash = World->SpawnActor<AActor>(ResolvedSplashClass, SplashLocation, FRotator::ZeroRotator))
	{
		Splash->SetLifeSpan(FMath::Max(SplashLifeSeconds, 0.1f));
	}
}

void APharaonCannonball::SpawnImpactExplosion()
{
	UWorld* World = GetWorld();
	if (!World || !ResolvedImpactFX)
	{
		return;
	}
	// Auto-destroying, self-owned system: it outlives the round (which retires this
	// same step) and cleans itself up when the effect completes.
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		World, ResolvedImpactFX, GetActorLocation(), GetActorRotation(),
		FVector(FMath::Max(ImpactExplosionScale, 0.1f)), /*bAutoDestroy*/ true,
		/*bAutoActivate*/ true);
}

void APharaonCannonball::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	LifeSeconds += DeltaSeconds;
	const double SurfaceZ = GetCurrentWaterSurfaceZ();
	const bool bAboveWater = GetActorLocation().Z > SurfaceZ;
	if (!bSplashSpawned && bWasAboveWater && !bAboveWater)
	{
		bSplashSpawned = true;
		SpawnWaterSplash(SurfaceZ);
	}
	bWasAboveWater = bAboveWater;

	const bool bSunk = GetActorLocation().Z < SurfaceZ - double(DespawnDepthBelowWater);
	if (bSunk || LifeSeconds > MaxLifetimeSeconds)
	{
		Destroy();
	}
}
