// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonShipPawn.h"
#include "PharaonLog.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DWorldSubsystem.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "UObject/ConstructorHelpers.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"

namespace
{
	// Knots per (cm/s): (cm/s -> m/s) / (0.514444 m/s per knot).
	constexpr double KnotsPerCmS = 0.01 / 0.514444;

	UStaticMesh* FindCube()
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
		return CubeFinder.Succeeded() ? CubeFinder.Object : nullptr;
	}
}

APharaonShipPawn::APharaonShipPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessPlayer = EAutoReceiveInput::Player0;

	// The Box3D body IS the root (like the chopper): it drives itself, so
	// GetActorRotation()/GetActorUpVector() are the live simulated pose and shape
	// children measure their offset from it with no root-driving bias.
	Body = CreateDefaultSubobject<UBox3DBodyComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->BodyType = EBox3DBodyType::Dynamic;
	Body->bEnableSleep = false;          // a ship under sail never sleeps
	Body->LinearDamping = 0.0f;          // hull drag comes from buoyancy, not here
	Body->AngularDamping = 0.0f;

	UStaticMesh* Cube = FindCube();

	// --- Collision shapes (compound hull). Sizes/positions applied in
	//     ApplyHullDimensions() so editing the UPROPERTYs reshapes the ship. ---
	Keel = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("Keel"));
	Keel->SetupAttachment(Body);

	Sterncastle = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("Sterncastle"));
	Sterncastle->SetupAttachment(Body);

	Forecastle = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("Forecastle"));
	Forecastle->SetupAttachment(Body);

	Helipad = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("Helipad"));
	Helipad->SetupAttachment(Body);

	// --- Placeholder visuals (engine cubes). Swap in galleon art later. ---
	auto MakeVisual = [this, Cube](const TCHAR* Name) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* M = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		M->SetupAttachment(Body);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetGenerateOverlapEvents(false);
		if (Cube)
		{
			M->SetStaticMesh(Cube);
		}
		return M;
	};
	KeelMesh = MakeVisual(TEXT("KeelMesh"));
	SterncastleMesh = MakeVisual(TEXT("SterncastleMesh"));
	ForecastleMesh = MakeVisual(TEXT("ForecastleMesh"));
	HelipadMesh = MakeVisual(TEXT("HelipadMesh"));

	// Single galleon hull mesh, shown only when ShipMeshOverride is set (see
	// ApplyShipMesh). No default mesh: it stays hidden until an override loads.
	HullMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HullMesh"));
	HullMesh->SetupAttachment(Body);
	HullMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HullMesh->SetGenerateOverlapEvents(false);
	HullMesh->SetVisibility(false);

	// --- Deterministic pontoon buoyancy. Grid/volume set in ConfigureBuoyancy. ---
	Buoyancy = CreateDefaultSubobject<UBox3DBuoyancyComponent>(TEXT("Buoyancy"));

	// --- Chase camera (NOT physics). Absolute rotation; Tick tracks heading
	//     only so it ignores heel/pitch. ---
	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(Body);
	SpringArm->SetUsingAbsoluteRotation(true);
	SpringArm->SetRelativeRotation(FRotator(CameraPitchDegrees, 0.0, 0.0));
	SpringArm->TargetArmLength = CameraDistance;
	SpringArm->bEnableCameraLag = true;
	SpringArm->CameraLagSpeed = CameraLagSpeed;
	SpringArm->bDoCollisionTest = false;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);

	ApplyHullDimensions();
	ApplyShipMesh();
}

void APharaonShipPawn::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyHullDimensions();
	ApplyShipMesh();
}

void APharaonShipPawn::ApplyHullDimensions()
{
	// Shapes: half-extents + local placement. Keel at the body origin.
	// Every hull box reports contacts so a ramming skiff and a landing chopper are
	// both detectable via the body's contact stream (both sides need this flag).
	if (Keel)
	{
		Keel->HalfExtent = KeelHalfExtent;
		Keel->Density = KeelDensity;
		Keel->Friction = HullFriction;
		Keel->bContactEvents = true;
		Keel->SetRelativeLocation(FVector::ZeroVector);
	}
	if (Sterncastle)
	{
		Sterncastle->HalfExtent = SterncastleHalfExtent;
		Sterncastle->Density = SuperstructureDensity;
		Sterncastle->Friction = HullFriction;
		Sterncastle->bContactEvents = true;
		Sterncastle->SetRelativeLocation(SterncastleCenter);
	}
	if (Forecastle)
	{
		Forecastle->HalfExtent = ForecastleHalfExtent;
		Forecastle->Density = SuperstructureDensity;
		Forecastle->Friction = HullFriction;
		Forecastle->bContactEvents = true;
		Forecastle->SetRelativeLocation(ForecastleCenter);
	}
	if (Helipad)
	{
		Helipad->HalfExtent = HelipadHalfExtent;
		Helipad->Density = SuperstructureDensity;
		Helipad->Friction = HelipadFriction;
		Helipad->bContactEvents = true;
		Helipad->SetRelativeLocation(HelipadCenter);
	}

	// Visuals track their shapes (relative scale is full extent / 100 for the
	// 1 m engine cube).
	auto SizeVisual = [](UStaticMeshComponent* M, const FVector& HalfExtent, const FVector& Center)
	{
		if (M)
		{
			M->SetRelativeScale3D(HalfExtent * 2.0 / 100.0);
			M->SetRelativeLocation(Center);
		}
	};
	SizeVisual(KeelMesh, KeelHalfExtent, FVector::ZeroVector);
	SizeVisual(SterncastleMesh, SterncastleHalfExtent, SterncastleCenter);
	SizeVisual(ForecastleMesh, ForecastleHalfExtent, ForecastleCenter);
	SizeVisual(HelipadMesh, HelipadHalfExtent, HelipadCenter);
}

void APharaonShipPawn::ApplyShipMesh()
{
	if (!HullMesh)
	{
		return;
	}

	// Load the galleon hull if an override is set. The art's frame is Y-along-
	// length with the bow at mesh −Y; MeshRelativeRotation (yaw +90°) turns it so
	// the bow faces pawn +X, and MeshRelativeLocation re-centres the mesh bounds
	// on the body origin (see the class header for the full derivation).
	UStaticMesh* Hull = ShipMeshOverride.IsNull() ? nullptr : ShipMeshOverride.LoadSynchronous();
	const bool bUseOverride = (Hull != nullptr);

	if (bUseOverride)
	{
		HullMesh->SetStaticMesh(Hull);
		HullMesh->SetRelativeLocationAndRotation(MeshRelativeLocation, MeshRelativeRotation);
		HullMesh->SetRelativeScale3D(FVector::OneVector);
	}
	HullMesh->SetVisibility(bUseOverride);

	// The placeholder cubes stand in only when there is no galleon mesh.
	const bool bShowCubes = !bUseOverride;
	for (UStaticMeshComponent* M : { KeelMesh.Get(), SterncastleMesh.Get(), ForecastleMesh.Get(), HelipadMesh.Get() })
	{
		if (M)
		{
			M->SetVisibility(bShowCubes);
		}
	}
}

void APharaonShipPawn::ConfigureBuoyancy()
{
	if (!Buoyancy)
	{
		return;
	}
	Buoyancy->WaterLevelZ = WaterLevelZ;
	Buoyancy->FluidDensity = FluidDensity;
	Buoyancy->LinearDragCoefficient = BuoyancyLinearDrag;
	Buoyancy->AngularDragCoefficient = BuoyancyAngularDrag;

	// Displacement is set explicitly (live-editor validated, see
	// TotalDisplacedVolume) rather than auto-derived from the keel box, so resting
	// draft stays predictable and is decoupled from the collision-box dimensions
	// (the castles ride above the waterline and must not inflate displacement).
	Buoyancy->TotalDisplacedVolume = TotalDisplacedVolume;

	// Explicit wide-base sample grid along the keel: length x beam at one depth.
	Buoyancy->SamplePointsLocal.Reset();
	const int32 NX = FMath::Max(SampleGridLength, 1);
	const int32 NY = FMath::Max(SampleGridBeam, 1);
	const double SpanX = KeelHalfExtent.X * SampleSpanFraction;
	const double SpanY = KeelHalfExtent.Y * SampleSpanFraction;
	for (int32 ix = 0; ix < NX; ++ix)
	{
		const double Fx = NX == 1 ? 0.0 : (double(ix) / double(NX - 1)) * 2.0 - 1.0; // -1..1
		for (int32 iy = 0; iy < NY; ++iy)
		{
			const double Fy = NY == 1 ? 0.0 : (double(iy) / double(NY - 1)) * 2.0 - 1.0;
			Buoyancy->SamplePointsLocal.Emplace(Fx * SpanX, Fy * SpanY, SampleDepthLocalZ);
		}
	}
}

void APharaonShipPawn::BeginPlay()
{
	Super::BeginPlay();
	ApplyHullDimensions();
	ConfigureBuoyancy();
	SpringArm->TargetArmLength = CameraDistance;
	SpringArm->CameraLagSpeed = CameraLagSpeed;
}

UBox3DWorldSubsystem* APharaonShipPawn::GetSubsystem() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
}

float APharaonShipPawn::GetSpeedKnots() const
{
	if (!Body || !Body->HasValidBody())
	{
		return 0.0f;
	}
	FVector V = Body->GetLinearVelocity();
	V.Z = 0.0;
	return float(V.Size() * KnotsPerCmS);
}

FVector APharaonShipPawn::GetHelipadWorldLocation() const
{
	const FVector LocalTop = HelipadCenter + FVector(0.0, 0.0, HelipadHalfExtent.Z);
	return GetActorTransform().TransformPosition(LocalTop);
}

void APharaonShipPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateSail(DeltaSeconds);
	UpdateCamera();
}

void APharaonShipPawn::UpdateSail(float DeltaSeconds)
{
	if (!Body || !Body->HasValidBody() || !GetWorld())
	{
		return;
	}
	const float Mass = Body->GetBodyMass();
	if (Mass <= 0.0f)
	{
		return;
	}

	// Integrate the sheet: W trims in toward 1, S eases out toward 0, then holds.
	if (FMath::Abs(SheetInput) > KINDA_SMALL_NUMBER)
	{
		SailSetting = FMath::Clamp(SailSetting + SheetInput * SailTrimRate * DeltaSeconds, 0.0f, 1.0f);
	}

	const FVector Forward = GetActorForwardVector();
	FVector WindDir = WindDirection;
	WindDir.Z = 0.0;
	WindDir = WindDir.GetSafeNormal();

	if (!bLoggedUnderway && Body->HasValidBody())
	{
		bLoggedUnderway = true;
		// Diagnostics: log tonnage + predicted flotation the first valid step.
		const double DisplacedM3 = double(TotalDisplacedVolume) * 1e-6;
		const double SubmergedFrac = DisplacedM3 > 0.0 ? double(Mass) / (double(FluidDensity) * DisplacedM3) : 0.0;
		UE_LOG(LogPharaon, Log,
			TEXT("MONTE CRISTO SYSTEM DIAGNOSTICS - PHARAON AFLOAT: DISPLACEMENT %.1f T, DISPLACED VOL %.1f M3, PREDICTED SUBMERSION %.0f%%"),
			Mass / 1000.0f, DisplacedM3, SubmergedFrac * 100.0);
	}

	// --- Sail drive: scalar magnitude, directed along the world wind ----------
	// Downwind (dot ~ +1) is fastest; into the wind (dot <= -offset) stalls.
	FVector Fwd2D = Forward; Fwd2D.Z = 0.0; Fwd2D = Fwd2D.GetSafeNormal();
	const float PointOfSail = FMath::Max(0.0f, float(FVector::DotProduct(WindDir, Fwd2D)) + SailStallOffset);
	const float DriveN = SailSetting * WindStrength * PointOfSail;
	if (DriveN > 0.0f && !WindDir.IsNearlyZero())
	{
		// N -> UE force units (kg*cm/s^2): multiply by 100.
		const FVector ForceUE = WindDir * (DriveN * 100.0f);
		const FVector MastWorld = GetActorTransform().TransformPosition(MastForcePoint);
		// Force above the centre of mass: the cross-wind component heels the ship.
		Body->AddForceAtLocation(ForceUE, MastWorld, true);
	}

	// --- Rudder: yaw torque about body up, gated by forward speed -------------
	if (FMath::Abs(RudderInput) > KINDA_SMALL_NUMBER)
	{
		const FVector Vel = Body->GetLinearVelocity();
		const float ForwardSpeed = FMath::Abs(float(FVector::DotProduct(Vel, Fwd2D))); // cm/s
		const float SpeedFactor = FMath::Clamp(ForwardSpeed / FMath::Max(RudderFullSpeedCmS, 1.0f), 0.0f, 1.0f);
		float YawTorque = RudderInput * RudderYawGain * Mass * SpeedFactor;
		YawTorque = FMath::Clamp(YawTorque, -MaxRudderTorque, MaxRudderTorque);
		Body->AddTorque(GetActorUpVector() * YawTorque, true);
	}

	// --- Thematic knots log while under sail (throttled ~1 s) -----------------
	if (SailSetting > 0.05f)
	{
		KnotsLogAccumulator += DeltaSeconds;
		if (KnotsLogAccumulator >= 1.0f)
		{
			KnotsLogAccumulator = 0.0f;
			UE_LOG(LogPharaon, Log, TEXT("SAILS SHEETED %.0f%% - MAKING %.1f KNOTS"),
				SailSetting * 100.0f, GetSpeedKnots());
		}
	}
	else
	{
		KnotsLogAccumulator = 0.0f;
	}
}

void APharaonShipPawn::UpdateCamera()
{
	if (!SpringArm)
	{
		return;
	}
	// Track heading (yaw) but ignore heel/pitch — a clean chase that never rolls.
	const float Yaw = GetActorRotation().Yaw;
	SpringArm->SetWorldRotation(FRotator(CameraPitchDegrees, Yaw, 0.0f));
}

ABox3DBodyActor* APharaonShipPawn::SpawnCrate(const FVector& LocalCenter)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	const FVector WorldCenter = GetActorTransform().TransformPosition(LocalCenter);
	const FTransform Xf(GetActorRotation(), WorldCenter);

	ABox3DBodyActor* Crate = World->SpawnActorDeferred<ABox3DBodyActor>(ABox3DBodyActor::StaticClass(), Xf);
	if (!Crate)
	{
		return nullptr;
	}
	Crate->GetBodyComponent()->BodyType = EBox3DBodyType::Dynamic;
	Crate->GetBodyComponent()->bEnableSleep = true;

	if (UStaticMesh* Cube = FindCube())
	{
		Crate->GetMeshComponent()->SetStaticMesh(Cube);
	}
	Crate->GetMeshComponent()->SetRelativeScale3D(CrateHalfExtent * 2.0 / 100.0);

	UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Crate);
	Shape->HalfExtent = CrateHalfExtent;
	Shape->Density = CrateDensity;      // < FluidDensity => floats when overboard
	Shape->Friction = CrateFriction;    // high => rides the deck
	Shape->AttachToComponent(Crate->GetBodyComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Shape->RegisterComponent();

	// Buoyancy so a crate that slides overboard floats rather than sinks.
	UBox3DBuoyancyComponent* CrateBuoyancy = NewObject<UBox3DBuoyancyComponent>(Crate);
	CrateBuoyancy->WaterLevelZ = WaterLevelZ;
	CrateBuoyancy->FluidDensity = FluidDensity;
	CrateBuoyancy->AutoSampleGrid = FIntPoint(2, 2);
	CrateBuoyancy->LinearDragCoefficient = 3000.0f;
	CrateBuoyancy->AngularDragCoefficient = 1500.0f;
	CrateBuoyancy->RegisterComponent();

	Crate->FinishSpawning(Xf);
	DeckCargo.Add(Crate);
	return Crate;
}

void APharaonShipPawn::ApplyHullDamage(float ReceivedImpulseMagnitude)
{
	HullDamage += FMath::Max(0.0f, ReceivedImpulseMagnitude);
	UE_LOG(LogPharaon, Warning,
		TEXT("MONTE CRISTO HULL HIT - ABSORBED %.0f kN*s, INTEGRITY %.0f%% (%.0f / %.0f)"),
		FMath::Max(0.0f, ReceivedImpulseMagnitude) / 1000.0f, GetHullIntegrityPercent(),
		HullDamage, HullDamageThreshold);
}

float APharaonShipPawn::GetHullIntegrityPercent() const
{
	if (HullDamageThreshold <= 0.0f)
	{
		return 0.0f;
	}
	return FMath::Clamp(100.0f * (1.0f - HullDamage / HullDamageThreshold), 0.0f, 100.0f);
}

int32 APharaonShipPawn::SpawnDeckCargo(int32 Count)
{
	if (Count <= 0)
	{
		return 0;
	}

	// Deck cargo zone: between the inner faces of the two castles, on the keel
	// top (deck surface = +KeelHalfExtent.Z), a hair above it so crates settle.
	const double DeckTopZ = KeelHalfExtent.Z + CrateHalfExtent.Z + 2.0;
	const double SternInnerX = SterncastleCenter.X + SterncastleHalfExtent.X; // fore face of aft castle
	const double ForeInnerX = ForecastleCenter.X - ForecastleHalfExtent.X;    // aft face of fore castle
	const double Margin = CrateHalfExtent.X + 20.0;
	const double MinX = SternInnerX + Margin;
	const double MaxX = ForeInnerX - Margin;

	// Two lateral columns; crates walk fore-to-aft filling the zone.
	const double ColY = FMath::Max(0.0, KeelHalfExtent.Y * 0.4 - CrateHalfExtent.Y);
	const int32 Columns = 2;
	const int32 Rows = FMath::DivideAndRoundUp(Count, Columns);
	int32 Spawned = 0;
	for (int32 r = 0; r < Rows && Spawned < Count; ++r)
	{
		const double Fx = Rows == 1 ? 0.5 : double(r) / double(Rows - 1);
		const double X = FMath::Lerp(MinX, MaxX, Fx);
		for (int32 c = 0; c < Columns && Spawned < Count; ++c)
		{
			const double Y = (c == 0 ? -ColY : ColY);
			if (SpawnCrate(FVector(X, Y, DeckTopZ)))
			{
				++Spawned;
			}
		}
	}

	UE_LOG(LogPharaon, Log, TEXT("MONTE CRISTO OPS: %d DECK CRATES LASHED (FRICTION %.2f) - RIDING THE PHARAON"),
		Spawned, CrateFriction);
	return Spawned;
}

// --- Enhanced Input ---------------------------------------------------------

void APharaonShipPawn::BuildDefaultInput()
{
	if (!SheetAction)
	{
		SheetAction = NewObject<UInputAction>(this, TEXT("IA_ShipSheet"));
		SheetAction->ValueType = EInputActionValueType::Axis1D;
	}
	if (!RudderAction)
	{
		RudderAction = NewObject<UInputAction>(this, TEXT("IA_ShipRudder"));
		RudderAction->ValueType = EInputActionValueType::Axis1D;
	}

	if (MappingContext)
	{
		return;
	}
	// Namespaced context so it coexists with the chopper's IMC_Pharaon.
	MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_PharaonShip"));

	// Sheet: W trims in (+1), S eases out (-1).
	MappingContext->MapKey(SheetAction, EKeys::W);
	{
		FEnhancedActionKeyMapping& M = MappingContext->MapKey(SheetAction, EKeys::S);
		M.Modifiers.Add(NewObject<UInputModifierNegate>(this));
	}

	// Rudder: D to starboard (+1), A to port (-1).
	MappingContext->MapKey(RudderAction, EKeys::D);
	{
		FEnhancedActionKeyMapping& M = MappingContext->MapKey(RudderAction, EKeys::A);
		M.Modifiers.Add(NewObject<UInputModifierNegate>(this));
	}
}

void APharaonShipPawn::PawnClientRestart()
{
	Super::PawnClientRestart();
	BuildDefaultInput();

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* InputSub = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				InputSub->ClearAllMappings();
				InputSub->AddMappingContext(MappingContext, 0);
			}
		}
	}
}

void APharaonShipPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	BuildDefaultInput();

	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		EIC->BindAction(SheetAction, ETriggerEvent::Triggered, this, &APharaonShipPawn::OnSheet);
		EIC->BindAction(SheetAction, ETriggerEvent::Completed, this, &APharaonShipPawn::OnSheet);
		EIC->BindAction(RudderAction, ETriggerEvent::Triggered, this, &APharaonShipPawn::OnRudder);
		EIC->BindAction(RudderAction, ETriggerEvent::Completed, this, &APharaonShipPawn::OnRudder);
	}
}

void APharaonShipPawn::OnSheet(const FInputActionValue& Value)
{
	SetSheetInput(Value.Get<float>());
}

void APharaonShipPawn::OnRudder(const FInputActionValue& Value)
{
	SetRudderInput(Value.Get<float>());
}
