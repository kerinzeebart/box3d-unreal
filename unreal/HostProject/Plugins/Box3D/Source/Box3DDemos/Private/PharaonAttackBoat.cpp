// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonAttackBoat.h"
#include "PharaonCannonball.h"
#include "PharaonLog.h"
#include "PharaonMeshFit.h"
#include "PharaonSalvage.h"
#include "PharaonShipPawn.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DDebrisPoolComponent.h"
#include "Box3DFloodingComponent.h"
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

	// Showcase art defaults (loaded only where the pack exists; see
	// PharaonMeshFit): a real wooden boat for the hull, ship's timbers for the
	// debris the shatter throws.
	BoatMeshOverride = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(
		TEXT("/Game/PharaonAssets/Meshes/Props/SM_Wooden_Boat_02.SM_Wooden_Boat_02")));
	for (int32 i = 0; i <= 5; ++i)
	{
		DebrisMeshes.Add(TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(
			FString::Printf(TEXT("/Game/PharaonAssets/Meshes/Props/SM_WoodBeam_%02d.SM_WoodBeam_%02d"), i, i))));
	}

	ApplyHullDimensions();
}

void APharaonAttackBoat::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyHullDimensions();
	// Art-pack hull, fitted over the collision box (never loads on the CDO; the
	// scaled cube from ApplyHullDimensions stays wherever the pack is absent).
	PharaonMeshFit::ApplyFitted(HullMesh, BoatMeshOverride, HullHalfExtent, FVector::ZeroVector,
		BoatMeshRelativeRotation);
}

void APharaonAttackBoat::ApplyHullDimensions()
{
	if (Hull)
	{
		Hull->HalfExtent = HullHalfExtent;
		Hull->Density = HullDensity;
		Hull->Friction = 0.4f;
	}
	if (HullMesh && HullMesh->GetStaticMesh() != nullptr)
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
	// Ride the rendered waves where a WaterBody exists; analytic plane otherwise.
	Buoyancy->SurfaceMode = EBox3DWaterSurfaceMode::WaterBody;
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
	// Re-fit after ApplyHullDimensions: its placeholder rescale must not stick
	// to a fitted art mesh (last writer wins, and the fit is idempotent).
	PharaonMeshFit::ApplyFitted(HullMesh, BoatMeshOverride, HullHalfExtent, FVector::ZeroVector,
		BoatMeshRelativeRotation);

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

	// Consume latches from the last step's contact dispatch first, from out here
	// where the world is not stepping. Shatter beats blast: a round arriving in
	// the same instant as the ram is a last-second kinetic save.
	if (bShatterPending)
	{
		ShatterFromImpact(PendingShatterLocation, PendingShatterVelocity);
		return; // ShatterFromImpact() destroys us.
	}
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
	// Round shot first: a hard-enough hit tears the skiff apart no matter its
	// seek state (even a capsized hulk splinters). Latched, not executed — this
	// runs during contact dispatch, inside the subsystem's event routing.
	if (!bShatterPending)
	{
		if (APharaonCannonball* Ball = Cast<APharaonCannonball>(OtherActor))
		{
			// Pre-step momentum: by contact-dispatch time the solver has already
			// spent the round's speed on this very hit (see GetImpactMomentum).
			if (Ball->GetImpactMomentum() >= ShatterMomentumThreshold && Ball->TryClaimStructuralImpact())
			{
				bShatterPending = true;
				PendingShatterLocation = Ball->GetActorLocation();
				PendingShatterVelocity = (Ball->Body && Ball->Body->HasValidBody())
					? Ball->Body->GetLinearVelocity()
					: FVector::ZeroVector;
				PendingShatterInstigator = Ball;
			}
			return; // a soft ball tap is just a shove; never arms the ram charge
		}
	}

	if (bBlastPending || bShatterPending || bDeadInTheWater)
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

			// Punch a hole at the ram point so the charge actually floods her.
			// Runs from UpdateSeek (outside the physics step) — AddBreach is safe
			// here. Body-local point is pure UE space (no Box3D conversion).
			if (UBox3DFloodingComponent* ShipFlooding = Target->FindComponentByClass<UBox3DFloodingComponent>())
			{
				const FVector LocalPoint = Target->GetActorTransform().InverseTransformPosition(Center);
				ShipFlooding->AddBreach(LocalPoint, BlastBreachAreaCm2);
			}

			// Visible damage: the ram tears splinters off the hull at the impact
			// point (outward = -Dir, back toward the skiff). Without this the
			// breach + hull damage are silent and the ship later "sinks with no
			// visible cause".
			if (UBox3DDebrisPoolComponent* ShipDebris = Target->FindComponentByClass<UBox3DDebrisPoolComponent>())
			{
				ShipDebris->SpawnBurst(Center, -Dir, FVector(0.0, 0.0, 250.0), 12);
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

void APharaonAttackBoat::ShatterFromImpact(const FVector& ImpactLocation, const FVector& ImpactVelocity)
{
	bShatterPending = false;
	UWorld* World = GetWorld();
	if (!World)
	{
		Destroy();
		return;
	}

	const FVector Center = GetActorLocation();
	const FVector SkiffVel = (Body && Body->HasValidBody()) ? Body->GetLinearVelocity() : FVector::ZeroVector;
	// Timber sprays down the shot line; fall back to hit->hull when the round
	// arrived with no recorded velocity (test setups, point-blank spawns).
	FVector Along = ImpactVelocity.GetSafeNormal();
	if (Along.IsNearlyZero())
	{
		Along = (Center - ImpactLocation).GetSafeNormal();
	}

	UE_LOG(LogPharaon, Warning, TEXT("HOSTILE SKIFF SHATTERED BY ROUND SHOT - TIMBER ON THE WATER"));

	const int32 NumMeshes = DebrisMeshes.Num();
	for (int32 i = 0; i < DebrisPlankCount; ++i)
	{
		// Deterministic fan: planks leave on evenly spaced bearings with staggered
		// heights (no RNG — the whole demo replays bit-exact), each aligned
		// long-axis along its own bearing so the wreck reads as torn planking.
		const double Ang = 2.0 * PI * double(i) / double(FMath::Max(DebrisPlankCount, 1));
		const FVector RadialN(FMath::Cos(Ang), FMath::Sin(Ang), 0.0);
		const FVector SpawnPos = Center + RadialN * (HullHalfExtent.X * 0.5) + FVector(0.0, 0.0, 40.0 + 14.0 * i);
		const FRotator SpawnRot(0.0, FMath::RadiansToDegrees(Ang), 0.0);
		const FTransform Xf(SpawnRot, SpawnPos);

		ABox3DBodyActor* Plank = World->SpawnActorDeferred<ABox3DBodyActor>(ABox3DBodyActor::StaticClass(), Xf);
		if (!Plank)
		{
			continue;
		}
		UBox3DBodyComponent* PlankBody = Plank->GetBodyComponent();
		PlankBody->BodyType = EBox3DBodyType::Dynamic;
		PlankBody->bEnableSleep = true;
		PlankBody->InitialLinearVelocity =
			SkiffVel + RadialN * DebrisScatterSpeed + Along * (DebrisScatterSpeed * 0.5) + FVector(0.0, 0.0, 150.0);
		// Alternating end-over-end tumble (rad/s), purely cosmetic chaos.
		PlankBody->InitialAngularVelocity = FVector(0.0, 0.0, (i % 2 == 0) ? 2.5 : -2.5);

		bool bFitted = false;
		if (NumMeshes > 0)
		{
			bFitted = PharaonMeshFit::ApplyFitted(Plank->GetMeshComponent(), DebrisMeshes[i % NumMeshes],
				DebrisPlankHalfExtent, FVector::ZeroVector);
		}
		if (!bFitted)
		{
			if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
			{
				Plank->GetMeshComponent()->SetStaticMesh(Cube);
			}
			Plank->GetMeshComponent()->SetRelativeScale3D(DebrisPlankHalfExtent * 2.0 / 100.0);
		}

		UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Plank);
		Shape->HalfExtent = DebrisPlankHalfExtent;
		Shape->Density = DebrisDensity; // < water: every plank floats
		Shape->Friction = 0.6f;
		Shape->AttachToComponent(PlankBody, FAttachmentTransformRules::KeepRelativeTransform);
		Shape->RegisterComponent();

		UBox3DBuoyancyComponent* PlankBuoyancy = NewObject<UBox3DBuoyancyComponent>(Plank);
		PlankBuoyancy->SurfaceMode = EBox3DWaterSurfaceMode::WaterBody; // analytic fallback when unbound
		PlankBuoyancy->WaterLevelZ = WaterLevelZ;
		PlankBuoyancy->FluidDensity = FluidDensity;
		PlankBuoyancy->AutoSampleGrid = FIntPoint(2, 2);
		PlankBuoyancy->LinearDragCoefficient = 900.0f;
		PlankBuoyancy->AngularDragCoefficient = 350.0f;
		PlankBuoyancy->RegisterComponent();

		Plank->FinishSpawning(Xf);
	}

	// The round is spent — it buried itself in the hull it tore apart. (Left
	// alive it keeps its remaining momentum and golfs planks out of the scene.)
	if (AActor* SpentRound = PendingShatterInstigator.Get())
	{
		SpentRound->Destroy();
	}
	PendingShatterInstigator.Reset();

	// The reward bobbing in the wreckage: powder and timber for the Monte Cristo.
	if (bDropSalvage)
	{
		const FTransform Xf(FQuat::Identity, Center + FVector(0.0, 0.0, 120.0));
		APharaonSalvage* Cask = World->SpawnActorDeferred<APharaonSalvage>(APharaonSalvage::StaticClass(), Xf);
		if (Cask)
		{
			Cask->WaterLevelZ = WaterLevelZ;
			Cask->FluidDensity = FluidDensity;
			Cask->TargetShip = Cast<APharaonShipPawn>(TargetShip.Get());
			if (Cask->Body)
			{
				Cask->Body->InitialLinearVelocity = SkiffVel * 0.5;
			}
			Cask->FinishSpawning(Xf);
		}
	}

	Destroy();
}
