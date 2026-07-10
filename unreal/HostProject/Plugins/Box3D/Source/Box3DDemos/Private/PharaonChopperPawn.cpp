// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonChopperPawn.h"
#include "PharaonLog.h"
#include "PharaonResourceComponent.h"

#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DDistanceJointComponent.h"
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

DEFINE_LOG_CATEGORY(LogPharaon);

APharaonChopperPawn::APharaonChopperPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessPlayer = EAutoReceiveInput::Player0;

	// The Box3D body IS the root: it drives itself, so GetActorRotation() is the
	// live simulated orientation and shape offsets are measured from it (no
	// root-driving scale/offset bias). Visuals + camera hang off it.
	Body = CreateDefaultSubobject<UBox3DBodyComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->BodyType = EBox3DBodyType::Dynamic;
	Body->bEnableSleep = false;          // a helicopter never sleeps
	Body->LinearDamping = 0.5f;          // air resistance: bleeds lateral drift so
	                                     // the chopper coasts to a stop (Desert
	                                     // Strike inertia). Higher = draggier.
	Body->AngularDamping = 2.0f;         // rotational drag: settles bank/yaw
	                                     // wobble. Higher = stiffer, less floaty.

	// Fuselage collision box (~4.0 x 1.6 x 1.4 m). Density 120 kg/m^3 keeps a
	// hollow airframe light (~1.1 t) rather than a solid block.
	Hull = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("Hull"));
	Hull->SetupAttachment(Body);
	Hull->HalfExtent = FVector(200.0, 80.0, 70.0);
	Hull->Density = 120.0f;
	Hull->Friction = 0.6f;
	Hull->bContactEvents = true; // so the resource model can detect a helipad landing

	// Visual placeholder cube, scaled to the hull; user swaps in real art later.
	FuselageMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FuselageMesh"));
	FuselageMesh->SetupAttachment(Body);
	FuselageMesh->SetRelativeScale3D(Hull->HalfExtent * 2.0 / 100.0);
	FuselageMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FuselageMesh->SetGenerateOverlapEvents(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		FuselageMesh->SetStaticMesh(CubeFinder.Object);
	}

	// Belly winch hardpoint, below the hull so the down-trace clears our own shape.
	Winch = CreateDefaultSubobject<UBox3DDistanceJointComponent>(TEXT("Winch"));
	Winch->SetupAttachment(Body);
	Winch->SetRelativeLocation(FVector(0.0, 0.0, -100.0));

	// Fuel + ammo. Non-scene component; the pawn drives it each fixed step.
	Resources = CreateDefaultSubobject<UPharaonResourceComponent>(TEXT("Resources"));

	// Top-down chase camera — NOT physics. Absolute rotation so it ignores the
	// chopper's bank/yaw and stays world-aligned; lag lets it trail smoothly.
	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(Body);
	SpringArm->SetUsingAbsoluteRotation(true);
	SpringArm->SetRelativeRotation(FRotator(-55.0, 0.0, 0.0)); // high downward pitch
	SpringArm->TargetArmLength = 1400.0f;
	SpringArm->bEnableCameraLag = true;
	SpringArm->CameraLagSpeed = 3.0f;
	SpringArm->bDoCollisionTest = false;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
}

void APharaonChopperPawn::BeginPlay()
{
	Super::BeginPlay();
	TargetAltitude = GetActorLocation().Z;
}

UBox3DWorldSubsystem* APharaonChopperPawn::GetSubsystem() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<UBox3DWorldSubsystem>() : nullptr;
}

float APharaonChopperPawn::GetHoverThrustNewtons() const
{
	if (!Body || !Body->HasValidBody() || !GetWorld())
	{
		return 0.0f;
	}
	const float Mass = Body->GetBodyMass();                     // kg
	const float GravityMag = FMath::Abs(GetWorld()->GetGravityZ()); // cm/s^2
	// Weight in AddForce units is Mass * GravityMag (kg*cm/s^2); /100 -> Newtons.
	return Mass * GravityMag * Body->GravityScale / 100.0f;
}

void APharaonChopperPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Resources)
	{
		Resources->UpdateResources(DeltaSeconds, GetCollectiveMagnitude());
	}
	UpdateFlight(DeltaSeconds);
}

void APharaonChopperPawn::UpdateFlight(float /*DeltaSeconds*/)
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

	const float GravityMag = FMath::Abs(GetWorld()->GetGravityZ());  // cm/s^2
	const float HoverForceUE = Mass * GravityMag * Body->GravityScale; // AddForce units
	const FVector UpVec = GetActorUpVector();

	if (!bLoggedAirborne)
	{
		bLoggedAirborne = true;
		UE_LOG(LogPharaon, Log,
			TEXT("MONTE CRISTO SYSTEM DIAGNOSTICS - PHARAON-1 AIRBORNE: AUW %.0f KG, HOVER THRUST %.1f kN COMMANDED"),
			Mass, GetHoverThrustNewtons() / 1000.0f);
	}

	// --- Collective: thrust along body up ---------------------------------
	float ThrustUE;
	if (bAltitudeHold && FMath::Abs(CollectiveInput) < 0.05f)
	{
		const float Z = GetActorLocation().Z;
		const float Vz = Body->GetLinearVelocity().Z;
		const float Correction = Mass * (AltitudeHoldP * (TargetAltitude - Z) - AltitudeHoldD * Vz);
		ThrustUE = HoverForceUE + Correction;
	}
	else
	{
		// Stick is live: follow altitude so it holds wherever we let go.
		TargetAltitude = GetActorLocation().Z;
		ThrustUE = HoverForceUE * (1.0f + CollectiveInput * CollectiveAuthority);
	}
	const float MaxThrustUE = HoverForceUE * (1.0f + CollectiveAuthority) * 1.5f + 1.0f;
	ThrustUE = FMath::Clamp(ThrustUE, 0.0f, MaxThrustUE);
	// Fuel starvation cuts thrust authority (autorotation-ish mush-down); rotor
	// torque authority is unaffected, so the pilot still has attitude control.
	if (Resources)
	{
		ThrustUE *= Resources->GetThrustAuthorityScale();
	}
	Body->AddForce(UpVec * ThrustUE, true);

	// --- Cyclic: PD torque leaning body-up toward the tilt target ----------
	FVector FwdXY = GetActorForwardVector(); FwdXY.Z = 0.0; FwdXY = FwdXY.GetSafeNormal();
	FVector RightXY = GetActorRightVector(); RightXY.Z = 0.0; RightXY = RightXY.GetSafeNormal();
	const FVector LeanDir = FwdXY * CyclicInput.X + RightXY * CyclicInput.Y;
	const float LeanMag = FMath::Min(static_cast<float>(LeanDir.Size()), 1.0f);

	FVector TargetUp = FVector::UpVector;
	if (LeanMag > KINDA_SMALL_NUMBER)
	{
		const FVector LeanN = LeanDir.GetSafeNormal();
		const float TiltRad = FMath::DegreesToRadians(MaxTiltDegrees) * LeanMag;
		TargetUp = FMath::Cos(TiltRad) * FVector::UpVector + FMath::Sin(TiltRad) * LeanN;
	}

	// Axis that rotates the current up-vector onto the target (magnitude ~ sin).
	const FVector ErrAxis = FVector::CrossProduct(UpVec, TargetUp);
	const FVector AngVel = Body->GetAngularVelocity();               // rad/s, UE axes
	const FVector AngVelPerp = AngVel - FVector::DotProduct(AngVel, UpVec) * UpVec; // drop yaw
	FVector LevelTorque = Mass * (CyclicResponseGain * ErrAxis - CyclicDampingGain * AngVelPerp);
	LevelTorque = LevelTorque.GetClampedToMaxSize(Mass * CyclicResponseGain);
	Body->AddTorque(LevelTorque, true);

	// --- Yaw: torque about body up ----------------------------------------
	if (FMath::Abs(YawInput) > KINDA_SMALL_NUMBER)
	{
		Body->AddTorque(UpVec * (Mass * YawRateGain * YawInput), true);
	}

	// --- Winch motor ------------------------------------------------------
	if (Winch && Winch->HasValidJoint())
	{
		Winch->SetMotorSpeed(WinchReelInput * WinchSpeed);
	}
}

bool APharaonChopperPawn::WinchAttach()
{
	UBox3DWorldSubsystem* Sub = GetSubsystem();
	if (!Sub || !Winch)
	{
		return false;
	}

	const FVector Start = Winch->GetComponentLocation();
	const FVector End = Start - FVector(0.0, 0.0, WinchRange);
	FBox3DHitResult Hit;
	if (!Sub->LineTraceSingle(Start, End, Hit) || !Hit.bBlockingHit || !Hit.HitActor)
	{
		UE_LOG(LogPharaon, Warning,
			TEXT("WINCH: NO CAPTURE - CABLE PAID OUT %.1f M, HOOK EMPTY"), WinchRange / 100.0f);
		return false;
	}

	// Configure a limited, motorised cable, then latch onto the target body.
	Winch->bEnableSpring = false;
	Winch->bEnableLimit = true;
	Winch->MinLength = 50.0f;
	Winch->MaxLength = FMath::Max(WinchRange, Hit.Distance + 50.0f);
	Winch->bEnableMotor = true;
	Winch->MaxMotorForce = WinchMaxForceN;
	Winch->MotorSpeed = 0.0f;

	if (!Winch->AttachTo(Hit.HitActor))
	{
		UE_LOG(LogPharaon, Warning, TEXT("WINCH: LATCH FAILED - TARGET %s CARRIES NO BODY"), *Hit.HitActor->GetName());
		return false;
	}

	float LoadKg = 0.0f;
	if (UBox3DBodyComponent* LoadBody = Hit.HitActor->FindComponentByClass<UBox3DBodyComponent>())
	{
		LoadKg = LoadBody->GetBodyMass();
	}
	UE_LOG(LogPharaon, Log,
		TEXT("WINCH: HOOK SET - LOAD %.0f KG AT %.1f M, CABLE TENSION NOMINAL"), LoadKg, Hit.Distance / 100.0f);
	return true;
}

void APharaonChopperPawn::WinchRelease()
{
	if (Winch && Winch->HasValidJoint())
	{
		UE_LOG(LogPharaon, Log,
			TEXT("WINCH: CABLE RELEASED - PAYLOAD AWAY, LINE %.1f M"), Winch->GetCurrentLength() / 100.0f);
	}
	if (Winch)
	{
		Winch->Detach();
	}
}

void APharaonChopperPawn::WinchToggle()
{
	if (IsWinchAttached())
	{
		WinchRelease();
	}
	else
	{
		WinchAttach();
	}
}

bool APharaonChopperPawn::IsWinchAttached() const
{
	return Winch && Winch->HasValidJoint();
}

// --- Gun --------------------------------------------------------------------

bool APharaonChopperPawn::FireGunAt(const FVector& Start, const FVector& Dir)
{
	UBox3DWorldSubsystem* Sub = GetSubsystem();
	if (!Sub)
	{
		return false;
	}
	if (Resources && !Resources->TryConsumeAmmo(1))
	{
		return false; // out of rounds
	}

	const FVector DirN = Dir.GetSafeNormal();
	if (DirN.IsNearlyZero())
	{
		return false;
	}
	const FVector End = Start + DirN * GunRange;

	FBox3DHitResult Hit;
	if (!Sub->LineTraceSingle(Start, End, Hit) || !Hit.bBlockingHit || !Hit.HitActor)
	{
		UE_LOG(LogPharaon, Log, TEXT("PHARAON-1 GUNS - ROUNDS AWAY, NO IMPACT (SPLASH)"));
		return false;
	}

	if (UBox3DBodyComponent* HitBody = Hit.HitActor->FindComponentByClass<UBox3DBodyComponent>())
	{
		// Kinetic hit: drive the round's momentum into the body at the impact
		// point. An off-centre/top-edge strike imparts spin -> flips a skiff.
		HitBody->AddImpulseAtLocation(DirN * GunImpulse, Hit.ImpactPoint, true);
		UE_LOG(LogPharaon, Log,
			TEXT("PHARAON-1 GUNS - ROUNDS ON %s AT %.0f M, %.0f kN*s DELIVERED"),
			*Hit.HitActor->GetName(), Hit.Distance / 100.0f, GunImpulse / 1000.0f);
		return true;
	}
	return false;
}

bool APharaonChopperPawn::FireGun()
{
	// Aim along the camera's forward (the pilot's line of sight); fall back to the
	// airframe's nose if there is no camera.
	FVector Start = GetActorLocation();
	FVector Dir = GetActorForwardVector();
	if (Camera)
	{
		Start = Camera->GetComponentLocation();
		Dir = Camera->GetForwardVector();
	}
	return FireGunAt(Start, Dir);
}

// --- Enhanced Input ---------------------------------------------------------

void APharaonChopperPawn::BuildDefaultInput()
{
	if (!CollectiveAction)
	{
		CollectiveAction = NewObject<UInputAction>(this, TEXT("IA_Collective"));
		CollectiveAction->ValueType = EInputActionValueType::Axis1D;
	}
	if (!CyclicAction)
	{
		CyclicAction = NewObject<UInputAction>(this, TEXT("IA_Cyclic"));
		CyclicAction->ValueType = EInputActionValueType::Axis2D;
	}
	if (!YawAction)
	{
		YawAction = NewObject<UInputAction>(this, TEXT("IA_Yaw"));
		YawAction->ValueType = EInputActionValueType::Axis1D;
	}
	if (!WinchReelAction)
	{
		WinchReelAction = NewObject<UInputAction>(this, TEXT("IA_WinchReel"));
		WinchReelAction->ValueType = EInputActionValueType::Axis1D;
	}
	if (!WinchToggleAction)
	{
		WinchToggleAction = NewObject<UInputAction>(this, TEXT("IA_WinchToggle"));
		WinchToggleAction->ValueType = EInputActionValueType::Boolean;
	}
	if (!FireGunAction)
	{
		FireGunAction = NewObject<UInputAction>(this, TEXT("IA_FireGun"));
		FireGunAction->ValueType = EInputActionValueType::Boolean;
	}

	if (MappingContext)
	{
		return;
	}
	MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_Pharaon"));

	// Collective: Space up (+1), LeftCtrl down (-1).
	MappingContext->MapKey(CollectiveAction, EKeys::SpaceBar);
	{
		FEnhancedActionKeyMapping& M = MappingContext->MapKey(CollectiveAction, EKeys::LeftControl);
		M.Modifiers.Add(NewObject<UInputModifierNegate>(this));
	}

	// Cyclic 2D: W +X (fwd), S -X (back), D +Y (right), A -Y (left).
	MappingContext->MapKey(CyclicAction, EKeys::W);
	{
		FEnhancedActionKeyMapping& M = MappingContext->MapKey(CyclicAction, EKeys::S);
		M.Modifiers.Add(NewObject<UInputModifierNegate>(this));
	}
	{
		FEnhancedActionKeyMapping& M = MappingContext->MapKey(CyclicAction, EKeys::D);
		M.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(this)); // X -> Y (default YXZ)
	}
	{
		FEnhancedActionKeyMapping& M = MappingContext->MapKey(CyclicAction, EKeys::A);
		M.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(this));
		M.Modifiers.Add(NewObject<UInputModifierNegate>(this));
	}

	// Yaw: E nose-right (+1), Q nose-left (-1).
	MappingContext->MapKey(YawAction, EKeys::E);
	{
		FEnhancedActionKeyMapping& M = MappingContext->MapKey(YawAction, EKeys::Q);
		M.Modifiers.Add(NewObject<UInputModifierNegate>(this));
	}

	// Winch reel: T pay out (+1), R reel in (-1).
	MappingContext->MapKey(WinchReelAction, EKeys::T);
	{
		FEnhancedActionKeyMapping& M = MappingContext->MapKey(WinchReelAction, EKeys::R);
		M.Modifiers.Add(NewObject<UInputModifierNegate>(this));
	}

	// Winch attach/release toggle: F.
	MappingContext->MapKey(WinchToggleAction, EKeys::F);

	// Gun: left mouse button.
	MappingContext->MapKey(FireGunAction, EKeys::LeftMouseButton);
}

void APharaonChopperPawn::PawnClientRestart()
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

void APharaonChopperPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	BuildDefaultInput();

	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		// Bind Triggered (value while held) and Completed (reset to 0 on release).
		EIC->BindAction(CollectiveAction, ETriggerEvent::Triggered, this, &APharaonChopperPawn::OnCollective);
		EIC->BindAction(CollectiveAction, ETriggerEvent::Completed, this, &APharaonChopperPawn::OnCollective);
		EIC->BindAction(CyclicAction, ETriggerEvent::Triggered, this, &APharaonChopperPawn::OnCyclic);
		EIC->BindAction(CyclicAction, ETriggerEvent::Completed, this, &APharaonChopperPawn::OnCyclic);
		EIC->BindAction(YawAction, ETriggerEvent::Triggered, this, &APharaonChopperPawn::OnYaw);
		EIC->BindAction(YawAction, ETriggerEvent::Completed, this, &APharaonChopperPawn::OnYaw);
		EIC->BindAction(WinchReelAction, ETriggerEvent::Triggered, this, &APharaonChopperPawn::OnWinchReel);
		EIC->BindAction(WinchReelAction, ETriggerEvent::Completed, this, &APharaonChopperPawn::OnWinchReel);
		EIC->BindAction(WinchToggleAction, ETriggerEvent::Started, this, &APharaonChopperPawn::OnWinchToggle);
		EIC->BindAction(FireGunAction, ETriggerEvent::Started, this, &APharaonChopperPawn::OnFireGun);
	}
}

void APharaonChopperPawn::OnCollective(const FInputActionValue& Value)
{
	SetCollectiveInput(Value.Get<float>());
}

void APharaonChopperPawn::OnCyclic(const FInputActionValue& Value)
{
	SetCyclicInput(Value.Get<FVector2D>());
}

void APharaonChopperPawn::OnYaw(const FInputActionValue& Value)
{
	SetYawInput(Value.Get<float>());
}

void APharaonChopperPawn::OnWinchReel(const FInputActionValue& Value)
{
	SetWinchReelInput(Value.Get<float>());
}

void APharaonChopperPawn::OnWinchToggle(const FInputActionValue& /*Value*/)
{
	WinchToggle();
}

void APharaonChopperPawn::OnFireGun(const FInputActionValue& /*Value*/)
{
	FireGun();
}
