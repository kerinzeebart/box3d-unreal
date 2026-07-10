// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonAttackBoat.h"
#include "PharaonLog.h"
#include "PharaonShipPawn.h"

#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DWorldSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"

APharaonAttackBoat::APharaonAttackBoat()
{
	PrimaryActorTick.bCanEverTick = true;

	// The Box3D body IS the root (same pattern as the chopper/ship): it drives
	// itself, so GetActorForwardVector()/GetActorUpVector() are the live pose.
	Body = CreateDefaultSubobject<UBox3DBodyComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->BodyType = EBox3DBodyType::Dynamic;
	Body->bEnableSleep = false;      // a hunting skiff never sleeps
	Body->LinearDamping = 0.0f;      // hull drag comes from buoyancy
	Body->AngularDamping = 0.5f;     // mild yaw settle so the rudder isn't twitchy

	Hull = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("Hull"));
	Hull->SetupAttachment(Body);
	Hull->bContactEvents = true;     // needed to detect the ram on the ship

	HullMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HullMesh"));
	HullMesh->SetupAttachment(Body);
	HullMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HullMesh->SetGenerateOverlapEvents(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		HullMesh->SetStaticMesh(CubeFinder.Object);
	}

	Buoyancy = CreateDefaultSubobject<UBox3DBuoyancyComponent>(TEXT("Buoyancy"));

	ApplyHullDimensions();
}

void APharaonAttackBoat::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyHullDimensions();
}

void APharaonAttackBoat::ApplyHullDimensions()
{
	if (Hull)
	{
		Hull->HalfExtent = HullHalfExtent;
		Hull->Density = HullDensity;
		Hull->Friction = 0.4f;
	}
	if (HullMesh)
	{
		HullMesh->SetRelativeScale3D(HullHalfExtent * 2.0 / 100.0);
	}
}

void APharaonAttackBoat::ConfigureBuoyancy()
{
	if (!Buoyancy)
	{
		return;
	}
	Buoyancy->WaterLevelZ = WaterLevelZ;
	Buoyancy->FluidDensity = FluidDensity;
	Buoyancy->AutoSampleGrid = FIntPoint(3, 2);
	// A skiff settles quickly; stiff drag keeps it from porpoising as it charges.
	Buoyancy->LinearDragCoefficient = 4000.0f;
	Buoyancy->AngularDragCoefficient = 3000.0f;
}

void APharaonAttackBoat::BeginPlay()
{
	Super::BeginPlay();
	ApplyHullDimensions();
	ConfigureBuoyancy();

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

	if (Body)
	{
		Body->OnBox3DContactBegin.AddDynamic(this, &APharaonAttackBoat::HandleContactBegin);
	}
}

UBox3DWorldSubsystem* APharaonAttackBoat::GetSubsystem() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
}

void APharaonAttackBoat::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateSeek(DeltaSeconds);
}

void APharaonAttackBoat::UpdateSeek(float DeltaSeconds)
{
	if (!Body || !Body->HasValidBody())
	{
		return;
	}

	// Fire any blast latched during the last step's contact dispatch first, from
	// out here where the world is not stepping.
	if (bBlastPending)
	{
		Detonate();
		return; // Detonate() destroys us.
	}

	if (bDeadInTheWater)
	{
		return; // flipped: inert hulk, buoyancy still floats it upside-down
	}

	// --- Capsize watch: a sustained loss of "up" is a kill -------------------
	const FVector UpVec = GetActorUpVector();
	if (UpVec.Z < CapsizeUpThreshold)
	{
		CapsizeTimer += DeltaSeconds;
		if (CapsizeTimer >= CapsizeSustainSeconds)
		{
			bDeadInTheWater = true;
			UE_LOG(LogPharaon, Log,
				TEXT("HOSTILE DEAD IN THE WATER - SKIFF CAPSIZED (up.Z=%.2f), SEEK OFFLINE"), UpVec.Z);
			return;
		}
	}
	else
	{
		CapsizeTimer = 0.0f;
	}

	AActor* Target = TargetShip;
	if (!Target)
	{
		return;
	}

	const float Mass = Body->GetBodyMass();
	if (Mass <= 0.0f)
	{
		return;
	}

	// --- Vector to the target (horizontal plane) -----------------------------
	FVector ToTarget = Target->GetActorLocation() - GetActorLocation();
	ToTarget.Z = 0.0;
	const double DistCm = ToTarget.Size();
	if (DistCm < KINDA_SMALL_NUMBER)
	{
		return;
	}
	const FVector ToTargetN = ToTarget / DistCm;

	// --- Propeller thrust toward the target, scaled by range -----------------
	// Directed straight at the ship (a suicide run), so closing does not depend
	// on the boat first swinging its bow round.
	const float ThrustN = FMath::Clamp(float(SeekForcePerMetre * (DistCm / 100.0)), 0.0f, SeekMaxForce);
	Body->AddForce(ToTargetN * (ThrustN * 100.0f), true); // N -> kg*cm/s^2

	// --- Rudder: yaw the bow toward the target, speed-scaled (ship rudder
	//     pattern, tuned aggressive) so the skiff visibly tracks the target ----
	FVector Fwd = GetActorForwardVector();
	Fwd.Z = 0.0;
	Fwd = Fwd.GetSafeNormal();
	const FVector Vel = Body->GetLinearVelocity();
	const float ForwardSpeed = FMath::Abs(float(FVector::DotProduct(Vel, Fwd))); // cm/s
	const float SpeedFactor = FMath::Clamp(ForwardSpeed / RudderFullSpeedCmS, MinRudderAuthority, 1.0f);
	// Signed heading error about world up: +Z cross gives left/right sign.
	const double HeadingError = FMath::Asin(FMath::Clamp(
		double(FVector::CrossProduct(Fwd, ToTargetN).Z), -1.0, 1.0)); // rad, [-pi/2..pi/2]
	const float YawTorque = float(HeadingError) * SeekYawGain * Mass * SpeedFactor;
	Body->AddTorque(FVector(0.0, 0.0, YawTorque), true);
}

void APharaonAttackBoat::HandleContactBegin(AActor* OtherActor, USceneComponent* /*OtherComponent*/)
{
	if (bBlastPending || bDeadInTheWater)
	{
		return;
	}
	// Only a ram on the target ship arms the charge.
	if (OtherActor && OtherActor == TargetShip)
	{
		bBlastPending = true;
		PendingBlastLocation = GetActorLocation();
	}
}

void APharaonAttackBoat::Detonate()
{
	bBlastPending = false;
	UWorld* World = GetWorld();
	AActor* Target = TargetShip;
	const FVector Center = PendingBlastLocation;

	UE_LOG(LogPharaon, Warning, TEXT("HOSTILE SKIFF INTERCEPTED HULL - BRACE BRACE BRACE"));

	// --- Directed blast into the ship at the ram point -----------------------
	if (Target)
	{
		if (UBox3DBodyComponent* ShipBody = Target->FindComponentByClass<UBox3DBodyComponent>())
		{
			FVector Dir = Target->GetActorLocation() - Center;
			Dir.Z = 0.0;
			Dir = Dir.GetSafeNormal();
			if (Dir.IsNearlyZero())
			{
				Dir = GetActorForwardVector().GetSafeNormal2D();
			}
			ShipBody->AddImpulseAtLocation(Dir * BlastImpulse, Center, true);

			// The Monte Cristo books the damage it just absorbed.
			if (APharaonShipPawn* Ship = Cast<APharaonShipPawn>(Target))
			{
				Ship->ApplyHullDamage(BlastImpulse);
			}
		}
	}

	// --- Radial scatter: every Box3D body within reach gets shoved out -------
	if (World)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			if (!Actor || Actor == this || Actor == Target)
			{
				continue;
			}
			UBox3DBodyComponent* OtherBody = Actor->FindComponentByClass<UBox3DBodyComponent>();
			if (!OtherBody || !OtherBody->HasValidBody() || OtherBody->BodyType != EBox3DBodyType::Dynamic)
			{
				continue;
			}
			FVector Radial = Actor->GetActorLocation() - Center;
			const double Dist = Radial.Size();
			if (Dist > BlastRadius || Dist < KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const float Falloff = FMath::Clamp(1.0f - float(Dist / BlastRadius), 0.0f, 1.0f);
			const FVector RadialN = Radial / Dist;
			OtherBody->AddImpulse(RadialN * (BlastRadialImpulse * Falloff), true);
		}
	}

	Destroy();
}
