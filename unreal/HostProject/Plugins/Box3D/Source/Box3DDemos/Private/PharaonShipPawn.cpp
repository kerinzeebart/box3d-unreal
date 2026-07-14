// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonShipPawn.h"
#include "PharaonCannonball.h"
#include "PharaonDamageNumber.h"
#include "PharaonLog.h"
#include "PharaonMeshFit.h"
#include "PharaonResourceComponent.h"
#include "PharaonSalvage.h"
#include "PharaonSinkMeterComponent.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DDebrisPoolComponent.h"
#include "Box3DFloodingComponent.h"
#include "Box3DRevoluteJointComponent.h"
#include "Box3DWorldSubsystem.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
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

	UNiagaraSystem* GetPharaonMuzzleFlash()
	{
		static TSoftObjectPtr<UNiagaraSystem> System(FSoftObjectPath(
			TEXT("/Game/NiagaraExamples/FX_Weapons/MuzzleFlashes/NS_MuzzleFlash.NS_MuzzleFlash")));
		return IsRunningCommandlet() ? nullptr : System.LoadSynchronous();
	}

	UNiagaraSystem* GetPharaonWoodImpact()
	{
		static TSoftObjectPtr<UNiagaraSystem> System(FSoftObjectPath(
			TEXT("/Game/NiagaraExamples/FX_Weapons/Impacts/NS_Impact_Wood.NS_Impact_Wood")));
		return IsRunningCommandlet() ? nullptr : System.LoadSynchronous();
	}

	UNiagaraSystem* GetPharaonUnderwaterBurst()
	{
		static TSoftObjectPtr<UNiagaraSystem> System(FSoftObjectPath(
			TEXT("/Game/NiagaraExamples/FX_Misc/NS_Bubble_Burst.NS_Bubble_Burst")));
		return IsRunningCommandlet() ? nullptr : System.LoadSynchronous();
	}

	void SpawnPharaonEffect(UObject* WorldContext, UNiagaraSystem* System,
		const FVector& Location, const FVector& Direction, float Scale)
	{
		if (!WorldContext || !System)
		{
			return;
		}
		const FRotator Rotation = Direction.IsNearlyZero()
			? FRotator::ZeroRotator : Direction.Rotation();
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			WorldContext, System, Location, Rotation, FVector(Scale), true, true,
			ENCPoolMethod::AutoRelease, true);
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

	// Thin, near-massless sail collision proxies (sized/placed in ApplyHullDimensions).
	// A cannonball crossing a sail raises a hit inside its bounds => a DIRECT sail hit.
	ForeSailShape = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("ForeSailShape"));
	ForeSailShape->SetupAttachment(Body);
	MainSailShape = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("MainSailShape"));
	MainSailShape->SetupAttachment(Body);
	MizzenSailShape = CreateDefaultSubobject<UBox3DBoxShapeComponent>(TEXT("MizzenSailShape"));
	MizzenSailShape->SetupAttachment(Body);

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

	// WaterBodyCustom does not subtract AWaterBodyExclusionVolume brushes from its
	// render mesh. A thin opaque deck insert gives the translucent water a local
	// scene-depth occluder and fills the source ship mesh's otherwise open interior.
	// Because this is a component it follows both player and enemy Box3D hulls.
	WaterExclusionMask = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WaterExclusionMask"));
	WaterExclusionMask->SetupAttachment(Body);
	WaterExclusionMask->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WaterExclusionMask->SetGenerateOverlapEvents(false);
	WaterExclusionMask->SetCastShadow(false);
	WaterExclusionMask->SetRenderInMainPass(true);
	WaterExclusionMask->SetRenderInDepthPass(true);
	if (Cube)
	{
		WaterExclusionMask->SetStaticMesh(Cube);
	}

	// --- Cosmetic ship parts. Attached to Body (masts/wheel/anchor) or to their
	//     mast/anchor (sails/holder). Pack-safe: no default mesh, hidden until
	//     ApplyShipParts loads the art (never in this ctor). No collision/overlap. ---
	auto MakePart = [this](const TCHAR* Name, USceneComponent* Parent) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* M = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		M->SetupAttachment(Parent);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetGenerateOverlapEvents(false);
		M->SetVisibility(false);
		return M;
	};
	ForeMastMesh = MakePart(TEXT("ForeMastMesh"), Body);
	MainMastMesh = MakePart(TEXT("MainMastMesh"), Body);
	MizzenMastMesh = MakePart(TEXT("MizzenMastMesh"), Body);
	ForeSailMesh = MakePart(TEXT("ForeSailMesh"), ForeMastMesh);
	MainSailMesh = MakePart(TEXT("MainSailMesh"), MainMastMesh);
	MizzenSailMesh = MakePart(TEXT("MizzenSailMesh"), MizzenMastMesh);
	WheelMesh = MakePart(TEXT("WheelMesh"), Body);
	AnchorMesh = MakePart(TEXT("AnchorMesh"), Body);
	AnchorHolderMesh = MakePart(TEXT("AnchorHolderMesh"), AnchorMesh);

	// Showcase art-pack soft defaults (loaded only where the pack exists).
	auto Ship = [](const TCHAR* Name) {
		return TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(
			FString::Printf(TEXT("/Game/PharaonAssets/Meshes/Ship/%s.%s"), Name, Name)));
	};
	ForeMastMeshOverride = Ship(TEXT("SM_ShipMast_00"));
	MainMastMeshOverride = Ship(TEXT("SM_ShipMast_01"));
	MizzenMastMeshOverride = Ship(TEXT("SM_ShipMast_02"));
	ForeSailMeshOverride = Ship(TEXT("SM_ShipSail_00"));
	MainSailMeshOverride = Ship(TEXT("SM_ShipSail_Open"));
	MizzenSailMeshOverride = Ship(TEXT("SM_ShipSail_01"));
	WheelMeshOverride = Ship(TEXT("SM_ShipWheel_00"));
	AnchorMeshOverride = Ship(TEXT("SM_Anchor_00"));
	AnchorHolderMeshOverride = Ship(TEXT("SM_AnchorHolder_00"));

	// --- Deterministic pontoon buoyancy. Grid/volume set in ConfigureBuoyancy. ---
	Buoyancy = CreateDefaultSubobject<UBox3DBuoyancyComponent>(TEXT("Buoyancy"));

	// --- Powder magazine: a galleon carries a modest ration of broadsides and
	//     re-arms from salvaged wrecks, so ammo is a real decision. Fuel side
	//     unused (UpdateResources is never called on a sailing hull). ---
	Resources = CreateDefaultSubobject<UPharaonResourceComponent>(TEXT("Resources"));
	Resources->AmmoCapacity = 24;

	// --- Battle damage: compartment flooding + splinter debris ---------------
	// Flooding's default 3x2 compartment grid lines up 1:1 with the buoyancy
	// sample grid (SampleGridLength x SampleGridBeam, both 3x2), so a flooded
	// compartment actually sheds displacement. Debris throws pooled splinters on
	// every breach. Both are plain actor components (no scene attachment).
	Flooding = CreateDefaultSubobject<UBox3DFloodingComponent>(TEXT("Flooding"));

	// Floating flood-to-sink meter hovering over the hull: screen-space, auto-hides
	// while dry, fills as she founders. Reads Flooding on tick; drives no gameplay.
	SinkMeter = CreateDefaultSubobject<UPharaonSinkMeterComponent>(TEXT("SinkMeter"));
	SinkMeter->SetupAttachment(Body);
	SinkMeter->SetRelativeLocation(FVector(0.0, 0.0, double(SinkMeterHeightCm)));

	Debris = CreateDefaultSubobject<UBox3DDebrisPoolComponent>(TEXT("Debris"));
	// Long splinter planks (vs the pool's 30 cm default): hull hits need to READ
	// at ship-combat camera distances or the whole breach pipeline looks inert.
	Debris->ChunkHalfExtentCm = FVector(60.0, 14.0, 9.0);
	// Real wooden splinters (planks, boards, sticks). Soft paths live here in the
	// demo, not in Box3DRuntime; index-assigned per chunk, null-safe on CI (engine
	// cube fallback). The art pack ships only in the showcase (UMCP) project.
	auto Wood = [](const TCHAR* Path) { return TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(Path)); };
	Debris->ChunkMeshVariants = {
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_WoodBeam_00.SM_WoodBeam_00")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_WoodBeam_02.SM_WoodBeam_02")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_WoodBeam_04.SM_WoodBeam_04")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_WoodBeam_06.SM_WoodBeam_06")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_WoodBeam_08.SM_WoodBeam_08")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_Pirate_Board_00.SM_Pirate_Board_00")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_Board_01.SM_Board_01")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_Sticks_Large_01.SM_Sticks_Large_01")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_Sticks_Large_03.SM_Sticks_Large_03")),
	};
	// Wood floats: buoyancy at the ship's own waterline (refreshed in BeginPlay).
	Debris->bFloatDebris = true;
	Debris->FloatWaterZ = WaterLevelZ;
	Debris->FloatBuoyancyFactor = 1.3f;
	Debris->FloatDragPerKg = 4.0f;
	Debris->FloatAngularDragPerSecond = 3.0f;
	Debris->VelocityInheritFraction = 0.18f;
	// Persistent wreckage: splinters linger 45 s (sim clock) and only shrink in the
	// last 20% of life, so a floating plank bobs at full size instead of visibly
	// dwindling. A deterministic float/sink mix (every 4th chunk sinks) reads as a
	// wood/iron wreck field.
	Debris->LifeSeconds = 45.0f;
	Debris->SinkEveryNth = 4;
	Debris->bWaterlogDebris = true;
	Debris->WaterlogDelaySeconds = 2.0f;
	Debris->WaterlogDurationSeconds = 12.0f;
	Debris->WaterlogDurationJitter = 0.33f;
	Debris->FounderedBuoyancyFactor = 0.25f;

	// Second pool for BIG wreckage — barrels, crates, beams, oars — shed by the
	// heavier breaches. Same component class; only the size and mesh set differ.
	HeavyDebris = CreateDefaultSubobject<UBox3DDebrisPoolComponent>(TEXT("HeavyDebris"));
	HeavyDebris->PoolSize = 12;
	HeavyDebris->ChunkHalfExtentCm = FVector(110.0, 26.0, 18.0);
	HeavyDebris->ChunkMeshVariants = {
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_Pirate_Barrel_00.SM_Pirate_Barrel_00")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_Barrel_03.SM_Barrel_03")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_Pirate_Crate_00.SM_Pirate_Crate_00")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_WoodBeam_01.SM_WoodBeam_01")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_Pirate_CannonBall_Crate.SM_Pirate_CannonBall_Crate")),
		Wood(TEXT("/Game/PharaonAssets/Meshes/Props/SM_Oar_00.SM_Oar_00")),
	};
	HeavyDebris->bFloatDebris = true;
	HeavyDebris->FloatWaterZ = WaterLevelZ;
	HeavyDebris->FloatBuoyancyFactor = 1.25f;
	HeavyDebris->FloatDragPerKg = 4.5f;
	HeavyDebris->FloatAngularDragPerSecond = 3.5f;
	HeavyDebris->VelocityInheritFraction = 0.12f;
	// Big wreckage also lingers 45 s with late fade; barrels/crates all float
	// (SinkEveryNth = 0), so the heavy pieces bob rather than mix in sinkers.
	HeavyDebris->LifeSeconds = 45.0f;
	HeavyDebris->SinkEveryNth = 0;
	HeavyDebris->bWaterlogDebris = true;
	HeavyDebris->WaterlogDelaySeconds = 4.0f;
	HeavyDebris->WaterlogDurationSeconds = 24.0f;
	HeavyDebris->WaterlogDurationJitter = 0.33f;
	HeavyDebris->FounderedBuoyancyFactor = 0.2f;

	// Showcase art pack defaults (loaded only where the pack exists — see
	// PharaonMeshFit; CI worlds keep the placeholder cubes).
	ShipMeshOverride = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(
		TEXT("/Game/PharaonAssets/Meshes/Ship/SM_ShipMainBody_00.SM_ShipMainBody_00")));
	CannonMeshOverride = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(
		TEXT("/Game/Artillery/StaticMesh/Cannon/SM_MERGED_StaticMeshActor_UAID_18C04D9CA3AE0CCB01_2097149640.SM_MERGED_StaticMeshActor_UAID_18C04D9CA3AE0CCB01_2097149640")));
	WaterExclusionMaterialOverride = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(
		TEXT("/Game/PharaonAssets/Materials/Instances/MI_Plankwood.MI_Plankwood")));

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

	CalibrateDeckPartLayout();
	ApplyHullDimensions();
	ApplyShipMesh();
}

void APharaonShipPawn::CalibrateDeckPartLayout()
{
	// Seat the deck parts ON the hull from the hull geometry constants, not magic
	// numbers, so a resized hull carries them (and nothing floats off-hull at
	// defaults). These stay EditAnywhere — this only sets the geometry-derived
	// default, run once from the constructor (not OnConstruction, so editor nudges
	// survive). The cosmetic deck guns already sit at GetGunportLocal.
	//   Wheel : sterncastle deck centreline, base on the deck top.
	WheelOffset = FVector(SterncastleCenter.X, 0.0,
		SterncastleCenter.Z + SterncastleHalfExtent.Z);
	//   Anchor: port bow flank (−Y beam), forward under the forecastle, just above
	//   the resting waterline (body origin ~ the waterline for this hull).
	AnchorOffset = FVector(ForecastleCenter.X, -KeelHalfExtent.Y, 200.0);
}

void APharaonShipPawn::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyHullDimensions();
	ApplyShipMesh();
	ApplyShipParts();
	RebuildCannonVisuals();
}

void APharaonShipPawn::ApplyHullDimensions()
{
	// Shapes: half-extents + local placement. Keel at the body origin.
	// Every hull box reports contacts so a ramming skiff and a landing chopper are
	// both detectable via the body's contact stream (both sides need this flag).
	// The keel and both castles opt into hit events: a fast enough collision on
	// any of them (a round, a ramming skiff) raises a b3ContactHitEvent that
	// HandleHullHit turns into a breach. bEnableHitEvents on one side of a pair is
	// enough to generate the event, so the impactor need not opt in.
	if (Keel)
	{
		Keel->HalfExtent = KeelHalfExtent;
		Keel->Density = KeelDensity;
		Keel->Friction = HullFriction;
		Keel->bContactEvents = true;
		Keel->bEnableHitEvents = true;
		Keel->SetRelativeLocation(FVector::ZeroVector);
	}
	if (Sterncastle)
	{
		Sterncastle->HalfExtent = SterncastleHalfExtent;
		Sterncastle->Density = SuperstructureDensity;
		Sterncastle->Friction = HullFriction;
		Sterncastle->bContactEvents = true;
		Sterncastle->bEnableHitEvents = true;
		Sterncastle->SetRelativeLocation(SterncastleCenter);
	}
	if (Forecastle)
	{
		Forecastle->HalfExtent = ForecastleHalfExtent;
		Forecastle->Density = SuperstructureDensity;
		Forecastle->Friction = HullFriction;
		Forecastle->bContactEvents = true;
		Forecastle->bEnableHitEvents = true;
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
	if (WaterExclusionMask)
	{
		WaterExclusionMask->SetRelativeLocation(WaterExclusionCenter);
		WaterExclusionMask->SetRelativeScale3D(WaterExclusionHalfExtent * 2.0 / 100.0);
	}

	// Sail proxies: thin near-massless boxes at each sail's cloth, opted into hit +
	// contact events so a ball crossing the canvas raises a hit the handler reads as
	// a direct SAIL strike. Tiny density keeps hull mass/draft unchanged.
	for (int32 s = 0; s < NumSails; ++s)
	{
		if (UBox3DBoxShapeComponent* Sail = GetSailShapeComponent(s))
		{
			Sail->HalfExtent = SailShapeHalfExtent;
			Sail->Density = SailShapeDensity;
			Sail->Friction = HullFriction;
			Sail->bContactEvents = true;
			Sail->bEnableHitEvents = true;
			Sail->SetRelativeLocation(GetSailShapeCenterLocal(s));
		}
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

	// Load the galleon hull where the art pack exists (guarded load: never from
	// the CDO constructor, silent when the package is absent). The art's frame is
	// Y-along-length with the bow at mesh −Y; MeshRelativeRotation (yaw +90°)
	// turns it so the bow faces pawn +X, and MeshRelativeLocation re-centres the
	// mesh bounds on the body origin (see the class header for the derivation).
	UStaticMesh* Hull = PharaonMeshFit::LoadIfPresent(ShipMeshOverride);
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

void APharaonShipPawn::ApplyShipParts()
{
	// Place + load each cosmetic part. Loading is pack-safe (LoadIfPresent refuses in
	// the CDO ctor and where the pack is absent): a part with no art stays hidden,
	// but its component still carries its body-space transform so a fracture can
	// spawn a body at the right place (engine-cube-free — CI keeps working).
	auto Place = [](UStaticMeshComponent* M, const FVector& Loc, const FRotator& Rot,
		const TSoftObjectPtr<UStaticMesh>& Soft)
	{
		if (!M)
		{
			return;
		}
		M->SetRelativeLocationAndRotation(Loc, Rot);
		UStaticMesh* Mesh = PharaonMeshFit::LoadIfPresent(Soft);
		if (Mesh)
		{
			M->SetStaticMesh(Mesh);
			M->SetRelativeScale3D(FVector::OneVector);
		}
		M->SetVisibility(Mesh != nullptr);
	};

	Place(ForeMastMesh, ForeMastOffset, MastMeshRelativeRotation, ForeMastMeshOverride);
	Place(MainMastMesh, MainMastOffset, MastMeshRelativeRotation, MainMastMeshOverride);
	Place(MizzenMastMesh, MizzenMastOffset, MastMeshRelativeRotation, MizzenMastMeshOverride);
	// Sails ride their mast (relative offset), so they detach with the mast.
	Place(ForeSailMesh, SailRelativeOffset, SailMeshRelativeRotation, ForeSailMeshOverride);
	Place(MainSailMesh, SailRelativeOffset, SailMeshRelativeRotation, MainSailMeshOverride);
	Place(MizzenSailMesh, SailRelativeOffset, SailMeshRelativeRotation, MizzenSailMeshOverride);
	Place(WheelMesh, WheelOffset, WheelMeshRelativeRotation, WheelMeshOverride);
	Place(AnchorMesh, AnchorOffset, AnchorMeshRelativeRotation, AnchorMeshOverride);
	Place(AnchorHolderMesh, AnchorHolderRelativeOffset, AnchorMeshRelativeRotation, AnchorHolderMeshOverride);
}

void APharaonShipPawn::ConfigureBuoyancy()
{
	if (!Buoyancy)
	{
		return;
	}
	// WaterBody mode binds to the level's water actor (exact rendered-wave
	// match); with none present it falls back to the analytic plane below.
	Buoyancy->SurfaceMode = WaterSurfaceMode;
	// The CartoonWaterShader material has independent WPO at roughly an 80 cm
	// aggregate amplitude, while the showcase WaterBody asset sums to 508.125 cm.
	// Scale the authoritative query so ships, cannonballs, and debris follow the
	// visible sea's amplitude without mutating the engine wave generator asset.
	Buoyancy->WaterBodyWaveAmplitudeScale = 80.0f / 508.125f;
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
	ApplyShipParts();
	ConfigureBuoyancy();

	if (WaterExclusionMask && !WaterExclusionMaterialOverride.IsNull())
	{
		const FString Pkg = WaterExclusionMaterialOverride.ToSoftObjectPath().GetLongPackageName();
		if (!Pkg.IsEmpty() && FPackageName::DoesPackageExist(Pkg))
		{
			if (UMaterialInterface* DeckMaterial = WaterExclusionMaterialOverride.LoadSynchronous())
			{
				WaterExclusionMask->SetMaterial(0, DeckMaterial);
			}
		}
	}

	// Pin flooding to the ACTUAL hull (keel + castles + helipad) so the new above-deck
	// sail collision proxies don't inflate the flooded volume/capacity — the flood
	// model must see the same hull it did before sails were added.
	if (Flooding)
	{
		FBox Hull(ForceInit);
		Hull += FBox(-KeelHalfExtent, KeelHalfExtent);
		Hull += FBox(SterncastleCenter - SterncastleHalfExtent, SterncastleCenter + SterncastleHalfExtent);
		Hull += FBox(ForecastleCenter - ForecastleHalfExtent, ForecastleCenter + ForecastleHalfExtent);
		Hull += FBox(HelipadCenter - HelipadHalfExtent, HelipadCenter + HelipadHalfExtent);
		Flooding->SetHullBoundsOverride(Hull.GetCenter(), Hull.GetExtent());
	}

	// Fracture bookkeeping: one slot per fracturable part.
	PartFractured.Init(false, NumShipParts);
	FracturedPartActors.Init(nullptr, NumShipParts);
	DamageFracturesTriggered = 0;

	// Sail detach bookkeeping: one slot per sail.
	SailDetached.Init(false, NumSails);
	DetachedSailActors.Init(nullptr, NumSails);
	SailHinges.Reset();

	// Deck-part hinge bookkeeping + salvage payout latch.
	DeckPartHinges.Reset();
	DanglingJointBreaks.Reset();
	bPaidSinkingSalvage = false;

	// Aimed-battery training state: one trained-aim slot per gun per side, initialised
	// to the "as laid" outboard muzzle line so the guns visibly slew onto a target.
	const int32 N = FMath::Max(NumGunsPerSide, 1);
	TrainedDirLocal.Init(FVector::ZeroVector, 2 * N);
	GunFiredThisVolley.Init(false, 2 * N);
	const double ElevRad = FMath::DegreesToRadians(MuzzleElevationDegrees);
	for (int32 Side : { -1, 1 })
	{
		bHasPendingTarget[Side > 0 ? 1 : 0] = false;
		for (int32 g = 0; g < N; ++g)
		{
			TrainedDirLocal[GunSlot(Side, g)] =
				FVector(0.0, double(Side) * FMath::Cos(ElevRad), FMath::Sin(ElevRad)).GetSafeNormal();
		}
	}

	SpringArm->TargetArmLength = CameraDistance;
	SpringArm->CameraLagSpeed = CameraLagSpeed;

	// Float the wooden wreckage on the ship's own water surface. Read the SAME
	// surface the buoyancy/flooding use (analytic plane in CI, rendered waves when a
	// WaterBody exists), on the deterministic sim clock, so debris rides the water
	// the hull rides. Falls back to WaterLevelZ set in the ctor if there is no
	// buoyancy component.
	float FloatZ = WaterLevelZ;
	if (Buoyancy)
	{
		const UBox3DWorldSubsystem* Sub = GetSubsystem();
		const float SimTime = Sub ? float(Sub->GetSimTimeSeconds()) : 0.0f;
		FloatZ = Buoyancy->GetWaterSurfaceZ(GetActorLocation(), SimTime);
	}
	if (Debris)
	{
		Debris->FloatWaterZ = FloatZ;
		const TWeakObjectPtr<UBox3DBuoyancyComponent> WeakBuoyancy = Buoyancy;
		Debris->FloatSurfaceProvider = [WeakBuoyancy, FloatZ](const FVector& WorldLocation, float SimTimeSeconds)
		{
			return WeakBuoyancy.IsValid()
				? WeakBuoyancy->GetWaterSurfaceZ(WorldLocation, SimTimeSeconds)
				: static_cast<double>(FloatZ);
		};
	}
	if (HeavyDebris)
	{
		HeavyDebris->FloatWaterZ = FloatZ;
		const TWeakObjectPtr<UBox3DBuoyancyComponent> WeakBuoyancy = Buoyancy;
		HeavyDebris->FloatSurfaceProvider = [WeakBuoyancy, FloatZ](const FVector& WorldLocation, float SimTimeSeconds)
		{
			return WeakBuoyancy.IsValid()
				? WeakBuoyancy->GetWaterSurfaceZ(WorldLocation, SimTimeSeconds)
				: static_cast<double>(FloatZ);
		};
	}

	// Hull hits (rounds, ramming skiffs) drive the breach/debris/flooding pipeline.
	if (Body)
	{
		Body->OnBox3DHit.AddDynamic(this, &APharaonShipPawn::HandleHullHit);
	}

	// A ship that founders pays out salvage: bind her own flooding sink signal.
	if (Flooding)
	{
		Flooding->OnSinkingStateChanged.AddDynamic(this, &APharaonShipPawn::HandleSinkingStateChanged);
	}
}

void APharaonShipPawn::HandleHullHit(AActor* OtherActor, FVector ImpactPoint, FVector ImpactNormal, float ApproachSpeedCmS)
{
	// Pooled splinters and heavy wreckage are ABox3DBodyActor instances. They must
	// not recursively breach a hull after being launched by the original shot.
	if (OtherActor && OtherActor->IsA<ABox3DBodyActor>())
	{
		return;
	}
	// The impact in pure UE body-local space (no Box3D conversion crosses here —
	// see the iron rules). Used for the sail test and the flooding hole.
	const FVector LocalPoint = GetActorTransform().InverseTransformPosition(ImpactPoint);

	// Direct SAIL hit first: a ball crossing a sail's thin proxy lands inside its
	// bounds. Canvas doesn't hole the hull — detach that sail onto its pivot and
	// book NOTHING on the hull (no breach, no flood, no damage), then bail.
	const int32 SailHit = SailIndexAtLocalPoint(LocalPoint);
	if (SailHit != INDEX_NONE)
	{
		DetachSail(SailHit, ImpactNormal);
		return;
	}

	// Direct WHEEL / ANCHOR hit next: those parts are OFF the damage ladder and shed
	// only when a round lands ON them (impact inside the part's padded box). Knock the
	// part onto its dangling hinge and book NOTHING on the hull, then bail — same
	// contract as a sail strike.
	const int32 DeckPartHit = DeckPartIndexAtLocalPoint(LocalPoint);
	if (DeckPartHit != INDEX_NONE)
	{
		DetachDeckPart(DeckPartHit, ImpactNormal);
		return;
	}

	// Impact energy proxy: the closing speed. Map it to a breach tier; a hit
	// slower than the small threshold is a harmless bump and books nothing.
	int32 Tier;
	float HoleAreaCm2;
	int32 DebrisCount;
	int32 HeavyCount;
	if (ApproachSpeedCmS >= BreachSpeedLarge)
	{
		Tier = 3; HoleAreaCm2 = BreachAreaLargeCm2; DebrisCount = BreachDebrisLarge; HeavyCount = HeavyDebrisLarge;
	}
	else if (ApproachSpeedCmS >= BreachSpeedMedium)
	{
		Tier = 2; HoleAreaCm2 = BreachAreaMediumCm2; DebrisCount = BreachDebrisMedium; HeavyCount = HeavyDebrisMedium;
	}
	else if (ApproachSpeedCmS >= BreachSpeedSmall)
	{
		Tier = 1; HoleAreaCm2 = BreachAreaSmallCm2; DebrisCount = BreachDebrisSmall; HeavyCount = HeavyDebrisSmall;
	}
	else
	{
		return; // below the breach floor: no structural damage
	}

	// A round may overlap more than one hull shape in the same dispatch, or retain
	// enough speed to re-impact later. Only its first accepted STRUCTURAL hit may
	// book effects, breach, flooding, damage and subclass armor. Sail/deck-part
	// classification and below-threshold taps deliberately returned before this.
	APharaonCannonball* Cannonball = Cast<APharaonCannonball>(OtherActor);
	if (Cannonball && !Cannonball->TryClaimStructuralImpact())
	{
		return;
	}

	// Below the waterline? Read the SAME surface the buoyancy/flooding use, on the
	// deterministic sim clock, so "takes on water" agrees with the flood model.
	bool bBelowWaterline = false;
	if (Buoyancy)
	{
		const UBox3DWorldSubsystem* Sub = GetSubsystem();
		const float SimTime = Sub ? float(Sub->GetSimTimeSeconds()) : 0.0f;
		bBelowWaterline = double(ImpactPoint.Z) < Buoyancy->GetWaterSurfaceZ(ImpactPoint, SimTime);
	}

	// Cosmetic followers only: physical fragments and their water response remain
	// entirely Box3D-driven. Scale the burst by the already accepted damage tier.
	const float EffectScale = FMath::Lerp(0.35f, 0.75f, float(Tier - 1) / 2.0f);
	SpawnPharaonEffect(this, GetPharaonWoodImpact(), ImpactPoint, ImpactNormal, EffectScale);
	if (bBelowWaterline)
	{
		SpawnPharaonEffect(this, GetPharaonUnderwaterBurst(), ImpactPoint,
			FVector::UpVector, EffectScale);
	}

	// Debris inherits the impactor's velocity; its momentum also books the hull
	// damage on the existing lose-condition meter (mass * closing speed).
	FVector ImpactorVelCmS = FVector::ZeroVector;
	float ImpactorMassKg = 0.0f;
	if (OtherActor)
	{
		if (const UBox3DBodyComponent* OtherBody = OtherActor->FindComponentByClass<UBox3DBodyComponent>())
		{
			if (OtherBody->HasValidBody())
			{
				ImpactorVelCmS = OtherBody->GetLinearVelocity();
				ImpactorMassKg = OtherBody->GetBodyMass();
			}
		}
	}

	if (Flooding)
	{
		Flooding->AddBreach(LocalPoint, HoleAreaCm2);
	}
	if (Debris)
	{
		Debris->SpawnBurst(ImpactPoint, ImpactNormal, ImpactorVelCmS, DebrisCount);
	}
	// Bigger breaches also shed heavy wreckage (barrels/crates/beams), inheriting
	// the impactor's velocity like the splinters. Tier 1 stays splinters-only.
	if (HeavyDebris && HeavyCount > 0)
	{
		HeavyDebris->SpawnBurst(ImpactPoint, ImpactNormal, ImpactorVelCmS, HeavyCount);
	}

	// Book the absorbed impulse (kg*cm/s). A cannonball always carries mass; fall
	// back to a nominal round if the impactor body is gone. ApplyHullDamage also
	// runs the damage-crossing fracture pipeline (deterministic, table order).
	const float MassProxyKg = ImpactorMassKg > 0.0f ? ImpactorMassKg : 100.0f;
	ApplyHullDamage(MassProxyKg * ApproachSpeedCmS);

	// Tier-3 (large) breach: the big-hit payoff — immediately snap off the next
	// intact MAST along the breach normal, on top of any damage-crossing fracture
	// above. Safe post-step (event dispatch): only hides components + spawns actors.
	if (Tier >= 3)
	{
		FVector BreachDir = ImpactNormal;
		BreachDir.Z = 0.0;
		FractureNextIntactPart(/*bMastsOnly*/ true, BreachDir);
	}

	// Combat juice: on top of the solver's real contact impulse, dump an extra
	// exaggeration impulse along +ImpactNormal (the knock-back direction — the
	// hit event's normal points into THIS hull, away from the impactor) at the
	// impact point, so the hull rocks/heels satisfyingly under fire. Bounded by
	// mass * closing speed, deterministic; HitImpulseScale <= 1 is a no-op. Runs
	// post-step (event dispatch), so this b3 call is outside a simulation step.
	if (Body && HitImpulseScale > 1.0f)
	{
		// Live combat knob (UBox3DCombatSettings / box3d.combat.ImpulseScale): a
		// global multiplier on this extra impulse, read per hit. 1 = the pawn's own
		// HitImpulseScale effect unchanged; 0 = juice off; the default 2.0 doubles
		// the knock-back. ExtraImpulse = (HitImpulseScale-1) * mass * speed * ImpulseScale.
		static IConsoleVariable* ImpulseScaleCVar =
			IConsoleManager::Get().FindConsoleVariable(TEXT("box3d.combat.ImpulseScale"));
		const float ImpulseScale = ImpulseScaleCVar ? ImpulseScaleCVar->GetFloat() : 1.0f;
		const float ExtraImpulse = (HitImpulseScale - 1.0f) * MassProxyKg * ApproachSpeedCmS * ImpulseScale;
		const FVector KnockDir = ImpactNormal.GetSafeNormal();
		if (ExtraImpulse > 0.0f && !KnockDir.IsNearlyZero())
		{
			Body->AddImpulseAtLocation(KnockDir * ExtraImpulse, ImpactPoint, true);
		}
	}

	++HullBreachCount;
	OnHullBreached.Broadcast(ImpactPoint, Tier, bBelowWaterline);

	// Floating combat damage number at the hit point (own + enemy hulls both route
	// here). Integer = round(momentum proxy / 1e4) where the momentum proxy is the
	// same mass * closing-speed the hull-damage meter books, so a bigger hit reads a
	// bigger number; tier scales the text size too. Cosmetic: NoCollision, engine-time
	// rise/fade — never interacts with the fixed-step physics.
	const int32 DamageInt = FMath::RoundToInt(MassProxyKg * ApproachSpeedCmS / 1.0e4f);
	SpawnDamageNumber(ImpactPoint, Tier, DamageInt);

	UE_LOG(LogPharaon, Warning,
		TEXT("MONTE CRISTO HOLED - TIER %d BREACH (%.0f cm2) AT %s, CLOSING %.0f cm/s, %s WATERLINE"),
		Tier, HoleAreaCm2, *ImpactPoint.ToCompactString(), ApproachSpeedCmS,
		bBelowWaterline ? TEXT("BELOW") : TEXT("ABOVE"));

	// Subclass hook (base no-op): the enemy man-o'-war accumulates hits per flooding
	// compartment here and blows fractured hull chunks off on the 2nd hit in a
	// compartment (or immediately on a tier-3). The breach/flood/damage above is the
	// single "affecting the ship" booking — the hook must NOT re-book any of it.
	OnHullHitProcessed(ImpactPoint, LocalPoint, ImpactNormal, Tier, ImpactorVelCmS, OtherActor);

	// Contact/hit delegates are dispatched after Box3D stepping. Keep the actor
	// valid until the whole event batch finishes; its lifetime claim blocks any
	// duplicate callbacks, then OnPostStep retires it before a catch-up step.
	if (Cannonball)
	{
		Cannonball->RetireAfterStructuralImpact();
	}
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
	UpdateCannonAiming(); // cosmetic: point the deck guns at their trained aim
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

	// Gun crews ram powder on the fixed step, same clock as everything else.
	PortReloadRemaining = FMath::Max(0.0f, PortReloadRemaining - DeltaSeconds);
	StarboardReloadRemaining = FMath::Max(0.0f, StarboardReloadRemaining - DeltaSeconds);

	// Aimed battery: slew the designated guns onto their solution and ignite the ones
	// that have come onto the bearing — all on this fixed step (deterministic).
	UpdateCannonTraining(DeltaSeconds);

	// Dangling deck parts: count down each hinged part's sim-clock life; when it runs
	// out, break the joint so the part falls free (a 2nd direct hit frees it sooner).
	for (int32 i = DanglingJointBreaks.Num() - 1; i >= 0; --i)
	{
		FDanglingJointBreak& B = DanglingJointBreaks[i];
		UBox3DRevoluteJointComponent* Joint = B.Joint.Get();
		if (!Joint || !Joint->HasValidJoint())
		{
			DanglingJointBreaks.RemoveAt(i); // already freed (2nd hit) or gone
			continue;
		}
		B.SecondsRemaining -= DeltaSeconds;
		if (B.SecondsRemaining <= 0.0f)
		{
			Joint->Detach();
			DanglingJointBreaks.RemoveAt(i);
		}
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

	// --- Sail drive -----------------------------------------------------------
	// Arcade helm (default): drive straight along hull-forward at full strength,
	// no point-of-sail term — the ship goes where she points and the mouse aims
	// the guns (Cannon-Fodder). Sim mode: the original scalar magnitude directed
	// along the world wind, gated by the point-of-sail dot (downwind fastest,
	// into the wind stalls). Either way the force goes in at MastForcePoint (well
	// above the CoM), so emergent pitch/heel from the off-CoM couple survives.
	FVector Fwd2D = Forward; Fwd2D.Z = 0.0; Fwd2D = Fwd2D.GetSafeNormal();
	FVector DriveDir;
	float DriveN;
	if (bArcadeHelm)
	{
		DriveDir = Fwd2D;
		DriveN = SailSetting * WindStrength;
	}
	else
	{
		const float PointOfSail = FMath::Max(0.0f, float(FVector::DotProduct(WindDir, Fwd2D)) + SailStallOffset);
		DriveDir = WindDir;
		DriveN = SailSetting * WindStrength * PointOfSail;
	}
	if (DriveN > 0.0f && !DriveDir.IsNearlyZero())
	{
		// N -> UE force units (kg*cm/s^2): multiply by 100.
		const FVector ForceUE = DriveDir * (DriveN * 100.0f);
		const FVector MastWorld = GetActorTransform().TransformPosition(MastForcePoint);
		Body->AddForceAtLocation(ForceUE, MastWorld, true);
	}

	// --- Rudder: yaw torque about body up, gated by forward speed -------------
	// Arcade helm raises the speed-gated authority to at least ArcadeRudderFloor
	// so the wheel bites at low way; sim mode keeps the pure speed gate (no
	// steerage at rest).
	if (FMath::Abs(RudderInput) > KINDA_SMALL_NUMBER)
	{
		const FVector Vel = Body->GetLinearVelocity();
		const float ForwardSpeed = FMath::Abs(float(FVector::DotProduct(Vel, Fwd2D))); // cm/s
		float SpeedFactor = FMath::Clamp(ForwardSpeed / FMath::Max(RudderFullSpeedCmS, 1.0f), 0.0f, 1.0f);
		if (bArcadeHelm)
		{
			SpeedFactor = FMath::Max(SpeedFactor, FMath::Clamp(ArcadeRudderFloor, 0.0f, 1.0f));
		}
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

	// Buoyancy so a crate that slides overboard floats rather than sinks. Same
	// water binding as the ship: rendered waves when a WaterBody exists.
	UBox3DBuoyancyComponent* CrateBuoyancy = NewObject<UBox3DBuoyancyComponent>(Crate);
	CrateBuoyancy->SurfaceMode = EBox3DWaterSurfaceMode::WaterBody;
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

FVector APharaonShipPawn::GetGunportLocal(int32 GunIndex, int32 Side) const
{
	const int32 N = FMath::Max(NumGunsPerSide, 1);
	const double Span = KeelHalfExtent.X * GunSpanFraction;
	const double Fx = (N == 1) ? 0.0 : (double(GunIndex) / double(N - 1)) * 2.0 - 1.0; // -1..1
	// Outboard of the beam by the ball radius + clearance, so a spawned round's
	// sphere never starts inside the keel box.
	const double Y = double(Side >= 0 ? 1 : -1) * (KeelHalfExtent.Y + CannonBallRadius + GunMuzzleOutboardOffset);
	return FVector(Fx * Span, Y, GunDeckLocalZ);
}

double APharaonShipPawn::GetGravityCmS2() const
{
	// Same source the subsystem seeds the world gravity from, and the buoyancy
	// component reads — never a hardcoded 980 (only the world-gone fallback).
	const UWorld* World = GetWorld();
	const double G = World ? double(FMath::Abs(World->GetGravityZ())) : 980.0;
	return G > 1.0 ? G : 980.0;
}

double APharaonShipPawn::SolveElevationRad(double R, double h, double v, double g)
{
	// A round leaves the muzzle at speed v from height h above the (flat) water,
	// and we want it to splash at horizontal range R. In the vertical plane of
	// fire, with u = tan(theta):
	//   0 = h + R*u - (g R^2 / 2 v^2)(1 + u^2)
	//   => k u^2 - R u + (k - h) = 0,   k = g R^2 / (2 v^2)
	// Low arc is the smaller root u = (R - sqrt(R^2 - 4 k (k - h))) / (2 k).
	// h = 0 collapses to the classic R = v^2 sin(2 theta)/g. If the discriminant
	// is negative the target is past max range -> fire for max range at 45 deg.
	const double MaxElev = PI * 0.25; // 45 deg clamp
	if (v <= KINDA_SMALL_NUMBER || g <= KINDA_SMALL_NUMBER || R <= 1.0)
	{
		return 0.0;
	}
	const double k = (g * R * R) / (2.0 * v * v);
	if (k <= KINDA_SMALL_NUMBER)
	{
		return 0.0;
	}
	const double Disc = R * R - 4.0 * k * (k - h);
	if (Disc < 0.0)
	{
		return MaxElev; // out of range: max-range shot
	}
	const double U = (R - FMath::Sqrt(Disc)) / (2.0 * k);
	const double Theta = FMath::Atan(U);
	return FMath::Clamp(Theta, -MaxElev, MaxElev);
}

int32 APharaonShipPawn::SelectFiringSide(const FVector& WorldTarget) const
{
	// Handedness: the hull's right vector is body +Y = starboard. A target with a
	// non-negative projection on the right vector lies off the starboard beam
	// (fire starboard, +1); a negative projection is to port / left of forward
	// (fire port, -1). All UE-space — no Box3D conversion crosses here.
	FVector ToTarget = WorldTarget - GetActorLocation();
	ToTarget.Z = 0.0;
	FVector Right = GetActorRightVector();
	Right.Z = 0.0;
	Right = Right.GetSafeNormal();
	return (FVector::DotProduct(ToTarget, Right) >= 0.0) ? 1 : -1;
}

FVector APharaonShipPawn::ComputeBallisticMuzzleDir(const FVector& MuzzleWorld, const FVector& WorldTarget) const
{
	FVector Horiz = WorldTarget - MuzzleWorld;
	Horiz.Z = 0.0;
	const double R = Horiz.Size();
	if (R < 1.0)
	{
		// Degenerate (target on the muzzle): fire flat along the world horizontal
		// bearing to the target if any, else keep it simple and fire level +X.
		return FVector(1.0, 0.0, 0.0);
	}
	const FVector HorizDir = Horiz / R;
	const double H = double(MuzzleWorld.Z) - double(WaterLevelZ); // muzzle height above water
	const double Theta = SolveElevationRad(R, H, double(MuzzleSpeedCmS), GetGravityCmS2());
	// World up/horizontal: the shell is a free projectile, so heel must not skew it.
	return (HorizDir * FMath::Cos(Theta) + FVector(0.0, 0.0, 1.0) * FMath::Sin(Theta)).GetSafeNormal();
}

int32 APharaonShipPawn::FireSalvo(int32 Side, bool bBallistic, const FVector& WorldTarget)
{
	Side = (Side >= 0) ? 1 : -1;
	UWorld* World = GetWorld();
	if (!World || !Body || !Body->HasValidBody())
	{
		return 0;
	}
	float& Reload = (Side > 0) ? StarboardReloadRemaining : PortReloadRemaining;
	if (Reload > 0.0f)
	{
		return 0; // crews still ramming powder on that side
	}

	const FTransform BodyXf = GetActorTransform();
	const FVector ShipVel = Body->GetLinearVelocity();
	// Fixed-elevation muzzle line in body space (sim mode): outboard along ±Y,
	// elevated a few degrees. With the ship heeled the whole battery heels with
	// her — aim by sailing. The ballistic path replaces this per-gun.
	const float ElevRad = FMath::DegreesToRadians(MuzzleElevationDegrees);
	const FVector FixedDir =
		BodyXf.TransformVectorNoScale(FVector(0.0, double(Side) * FMath::Cos(ElevRad), FMath::Sin(ElevRad)));

	int32 Fired = 0;
	for (int32 g = 0; g < NumGunsPerSide; ++g)
	{
		if (!Resources || !Resources->TryConsumeAmmo(1))
		{
			break; // magazine dry mid-salvo (TryConsumeAmmo logs GUNS DRY)
		}

		const FVector MuzzleWorld = BodyXf.TransformPosition(GetGunportLocal(g, Side));
		// Ballistic: solve each gun's elevation for the target's range; sim: fixed.
		const FVector MuzzleDir =
			bBallistic ? ComputeBallisticMuzzleDir(MuzzleWorld, WorldTarget) : FixedDir;

		const FTransform BallXf(FQuat::Identity, MuzzleWorld);
		APharaonCannonball* Ball =
			World->SpawnActorDeferred<APharaonCannonball>(APharaonCannonball::StaticClass(), BallXf);
		if (!Ball)
		{
			break;
		}
			Ball->Radius = CannonBallRadius;
			Ball->Density = CannonBallDensity;
			Ball->WaterLevelZ = WaterLevelZ;
			const TWeakObjectPtr<UBox3DBuoyancyComponent> WeakBuoyancy = Buoyancy;
			Ball->WaterSurfaceProvider = [WeakBuoyancy, FallbackZ = WaterLevelZ](const FVector& P, float SimTime)
			{
				return WeakBuoyancy.IsValid()
					? WeakBuoyancy->GetWaterSurfaceZ(P, SimTime)
					: static_cast<double>(FallbackZ);
			};
		// Sim broadside leaves at muzzle speed relative to the SHIP (inherit her
		// way). Aimed fire launches from the muzzle at rest so the ballistic
		// solution lands where the player aimed regardless of the ship's motion.
		Ball->Body->InitialLinearVelocity =
			MuzzleDir * MuzzleSpeedCmS + (bBallistic ? FVector::ZeroVector : ShipVel);
		Ball->FinishSpawning(BallXf);
		SpawnPharaonEffect(this, GetPharaonMuzzleFlash(), MuzzleWorld, MuzzleDir, 0.4f);

		// Newton's third law, uncheated: the hull absorbs the round's launch
		// momentum at the gunport, up at gun-deck height — the recoil heel of a
		// full broadside is this line, not a scripted lean.
		const float BallMomentum = Ball->ComputeMassKg() * MuzzleSpeedCmS;
		Body->AddImpulseAtLocation(-MuzzleDir * BallMomentum, MuzzleWorld, true);
		++Fired;
	}

	if (Fired > 0)
	{
		Reload = BroadsideReloadSeconds;
		UE_LOG(LogPharaon, Log, TEXT("BROADSIDE %s - %d GUNS SPOKE, IRON ON THE WATER (MAGAZINE %d)"),
			Side > 0 ? TEXT("STARBOARD") : TEXT("PORT"), Fired, Resources ? Resources->GetAmmo() : 0);
	}
	return Fired;
}

int32 APharaonShipPawn::FireBroadside(int32 Side)
{
	return FireSalvo(Side, /*bBallistic*/ false, FVector::ZeroVector);
}

bool APharaonShipPawn::FireAtWorldLocation(FVector WorldTarget)
{
	// Designate, don't fire: the deck guns on the target's beam TRAIN onto the bearing
	// over the next fixed steps (UpdateCannonTraining) and ignite as each comes onto
	// its solution — "cannons take time to lay". Q/E broadsides still fire as laid.
	if (!Body || !Body->HasValidBody())
	{
		return false;
	}
	const int32 Side = SelectFiringSide(WorldTarget);
	const int32 sb = (Side > 0) ? 1 : 0;
	const int32 N = FMath::Max(NumGunsPerSide, 1);
	if (GunFiredThisVolley.Num() < 2 * N)
	{
		GunFiredThisVolley.Init(false, 2 * N);
	}
	// A fresh designation (no volley in flight on this side) loads all its guns; a
	// re-designation while a volley is already training only RETARGETS — it never
	// re-loads already-fired guns, so it cannot double-spend ammo.
	if (!bHasPendingTarget[sb])
	{
		for (int32 g = 0; g < N; ++g)
		{
			GunFiredThisVolley[GunSlot(Side, g)] = false;
		}
	}
	PendingTarget[sb] = WorldTarget;
	bHasPendingTarget[sb] = true;
	return true;
}

int32 APharaonShipPawn::GunSlot(int32 Side, int32 GunIndex) const
{
	const int32 N = FMath::Max(NumGunsPerSide, 1);
	return (Side > 0 ? N : 0) + FMath::Clamp(GunIndex, 0, N - 1);
}

bool APharaonShipPawn::FireOneGun(int32 Side, int32 GunIndex, const FVector& MuzzleDirWorld)
{
	UWorld* World = GetWorld();
	if (!World || !Body || !Body->HasValidBody())
	{
		return false;
	}
	if (!Resources || !Resources->TryConsumeAmmo(1))
	{
		return false; // magazine dry
	}
	const FVector Dir = MuzzleDirWorld.GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		return false;
	}

	const FTransform BodyXf = GetActorTransform();
	const FVector MuzzleWorld = BodyXf.TransformPosition(GetGunportLocal(GunIndex, Side));
	const FTransform BallXf(FQuat::Identity, MuzzleWorld);
	APharaonCannonball* Ball =
		World->SpawnActorDeferred<APharaonCannonball>(APharaonCannonball::StaticClass(), BallXf);
	if (!Ball)
	{
		return false;
	}
	Ball->Radius = CannonBallRadius;
	Ball->Density = CannonBallDensity;
	Ball->WaterLevelZ = WaterLevelZ;
	const TWeakObjectPtr<UBox3DBuoyancyComponent> WeakBuoyancy = Buoyancy;
	Ball->WaterSurfaceProvider = [WeakBuoyancy, FallbackZ = WaterLevelZ](const FVector& P, float SimTime)
	{
		return WeakBuoyancy.IsValid()
			? WeakBuoyancy->GetWaterSurfaceZ(P, SimTime)
			: static_cast<double>(FallbackZ);
	};
	// Aimed fire launches from the muzzle at rest (no ship-velocity inherit) so the
	// ballistic solution lands where the player aimed regardless of the ship's way.
	Ball->Body->InitialLinearVelocity = Dir * MuzzleSpeedCmS;
	Ball->FinishSpawning(BallXf);
	SpawnPharaonEffect(this, GetPharaonMuzzleFlash(), MuzzleWorld, Dir, 0.4f);

	// Newton's third law: the hull absorbs the round's launch momentum at the gunport.
	const float BallMomentum = Ball->ComputeMassKg() * MuzzleSpeedCmS;
	Body->AddImpulseAtLocation(-Dir * BallMomentum, MuzzleWorld, true);
	return true;
}

void APharaonShipPawn::UpdateCannonTraining(float DeltaSeconds)
{
	if (!Body || !Body->HasValidBody())
	{
		return;
	}
	const int32 N = FMath::Max(NumGunsPerSide, 1);
	if (TrainedDirLocal.Num() < 2 * N || GunFiredThisVolley.Num() < 2 * N)
	{
		return; // not initialised (pre-BeginPlay)
	}

	const FTransform BodyXf = GetActorTransform();
	const double MaxSlewDeg = double(CannonTrainRateDegPerS) * double(DeltaSeconds);

	for (int32 Side : { -1, 1 })
	{
		const int32 sb = (Side > 0) ? 1 : 0;
		if (!bHasPendingTarget[sb])
		{
			continue;
		}
		float& Reload = (Side > 0) ? StarboardReloadRemaining : PortReloadRemaining;

		int32 PendingCount = 0;
		int32 FiredCount = 0;
		for (int32 g = 0; g < N; ++g)
		{
			const int32 Slot = GunSlot(Side, g);
			const FVector MuzzleWorld = BodyXf.TransformPosition(GetGunportLocal(g, Side));
			const FVector DesiredWorld = ComputeBallisticMuzzleDir(MuzzleWorld, PendingTarget[sb]);
			FVector DesiredLocal = BodyXf.InverseTransformVectorNoScale(DesiredWorld).GetSafeNormal();
			if (DesiredLocal.IsNearlyZero())
			{
				DesiredLocal = TrainedDirLocal[Slot];
			}

			// Slew the trained aim toward the solution by at most MaxSlewDeg this step.
			FVector Trained = TrainedDirLocal[Slot].GetSafeNormal();
			if (Trained.IsNearlyZero())
			{
				Trained = DesiredLocal;
			}
			const double CosAng = FMath::Clamp(double(FVector::DotProduct(Trained, DesiredLocal)), -1.0, 1.0);
			const double AngDeg = FMath::RadiansToDegrees(FMath::Acos(CosAng));
			if (AngDeg <= MaxSlewDeg || AngDeg < KINDA_SMALL_NUMBER)
			{
				Trained = DesiredLocal;
			}
			else
			{
				Trained = FMath::Lerp(Trained, DesiredLocal, MaxSlewDeg / AngDeg).GetSafeNormal();
			}
			TrainedDirLocal[Slot] = Trained;

			if (GunFiredThisVolley[Slot])
			{
				++FiredCount;
				continue;
			}
			++PendingCount;

			// Ignite only when this gun is on the bearing AND its side has reloaded.
			if (Reload <= 0.0f)
			{
				const double AimErr = FMath::RadiansToDegrees(
					FMath::Acos(FMath::Clamp(double(FVector::DotProduct(Trained, DesiredLocal)), -1.0, 1.0)));
				if (AimErr <= double(CannonFireAlignmentDeg))
				{
					const FVector TrainedWorld = BodyXf.TransformVectorNoScale(Trained).GetSafeNormal();
					if (FireOneGun(Side, g, TrainedWorld))
					{
						GunFiredThisVolley[Slot] = true;
						--PendingCount;
						++FiredCount;
					}
				}
			}
		}

		// Volley bookkeeping. When every gun has fired, arm the side's reload and clear
		// the designation. If the magazine has run dry with guns still unfired, end the
		// volley too (arming reload only if at least one round actually left).
		if (PendingCount == 0)
		{
			Reload = BroadsideReloadSeconds;
			bHasPendingTarget[sb] = false;
		}
		else if (Reload <= 0.0f && (!Resources || Resources->GetAmmo() <= 0))
		{
			if (FiredCount > 0)
			{
				Reload = BroadsideReloadSeconds;
			}
			bHasPendingTarget[sb] = false;
		}
	}
}

void APharaonShipPawn::UpdateCannonAiming()
{
	// Cosmetic only: rotate each deck-gun mesh to its trained aim. Reads the sim-
	// advanced trained state, never writes it. CannonVisuals order matches GunSlot
	// (port guns first, then starboard) — see RebuildCannonVisuals.
	if (CannonVisuals.Num() == 0)
	{
		return;
	}
	const int32 N = FMath::Max(NumGunsPerSide, 1);
	if (TrainedDirLocal.Num() < 2 * N)
	{
		return;
	}
	int32 Vis = 0;
	for (int32 Side : { -1, 1 })
	{
		for (int32 g = 0; g < N && Vis < CannonVisuals.Num(); ++g, ++Vis)
		{
			UStaticMeshComponent* Gun = CannonVisuals[Vis];
			if (!Gun)
			{
				continue;
			}
			const FVector AimLocal = TrainedDirLocal[GunSlot(Side, g)].GetSafeNormal();
			if (AimLocal.IsNearlyZero())
			{
				continue;
			}
			// Barrel points along body +X after MakeFromX; compose the art's own axis
			// correction (same convention as the fitted static placement).
			const FQuat ComposedQ = FRotationMatrix::MakeFromX(AimLocal).ToQuat() * CannonMeshRelativeRotation.Quaternion();
			Gun->SetRelativeRotation(ComposedQ);
		}
	}
}

FVector APharaonShipPawn::GetAimSideMuzzleCentroid(FVector WorldTarget) const
{
	const int32 Side = SelectFiringSide(WorldTarget);
	const FTransform BodyXf = GetActorTransform();
	const int32 N = FMath::Max(NumGunsPerSide, 1);
	FVector Sum = FVector::ZeroVector;
	for (int32 g = 0; g < N; ++g)
	{
		Sum += BodyXf.TransformPosition(GetGunportLocal(g, Side));
	}
	return Sum / double(N);
}

float APharaonShipPawn::GetMaxGunRangeCm() const
{
	// Optimal-angle range from the elevated gun deck: (v/g) * sqrt(v^2 + 2 g h),
	// h ~= the gun-deck height above water (the hull floats near body origin, so
	// the muzzle sits ~GunDeckLocalZ above the waterline). Collapses to v^2/g for
	// a deck at the waterline.
	const double V = double(MuzzleSpeedCmS);
	const double G = GetGravityCmS2();
	const double H = FMath::Max(0.0, double(GunDeckLocalZ) - double(WaterLevelZ) + double(GetActorLocation().Z));
	return float((V / G) * FMath::Sqrt(V * V + 2.0 * G * H));
}

void APharaonShipPawn::RebuildCannonVisuals()
{
	for (UStaticMeshComponent* Old : CannonVisuals)
	{
		if (Old)
		{
			Old->DestroyComponent();
		}
	}
	CannonVisuals.Reset();

	// Cosmetic only, and only where the art pack lives (never on the CDO).
	UStaticMesh* CannonMesh = PharaonMeshFit::LoadIfPresent(CannonMeshOverride);
	if (!CannonMesh || !Body)
	{
		return;
	}

	for (int32 Side : { -1, 1 })
	{
		for (int32 g = 0; g < NumGunsPerSide; ++g)
		{
			UStaticMeshComponent* Gun = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
			Gun->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Gun->SetGenerateOverlapEvents(false);
			Gun->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
			Gun->RegisterComponent();

			// Sit the carriage inboard of its gunport, on the gun deck, muzzle
			// pointing outboard (mesh fitted X-along-barrel, then yawed ±90°).
			FVector GunLocal = GetGunportLocal(g, Side);
			GunLocal.Y = double(Side) * (KeelHalfExtent.Y - CannonVisualHalfExtent.X * 0.5);
			const FRotator OutboardYaw(0.0, Side > 0 ? 90.0 : -90.0, 0.0);
			const FQuat ComposedQ = OutboardYaw.Quaternion() * CannonMeshRelativeRotation.Quaternion();
			// Barrel is X-long pre-yaw; after the ±90° yaw it spans Y in body space.
			const FVector BodyFrameExtent(CannonVisualHalfExtent.Y, CannonVisualHalfExtent.X, CannonVisualHalfExtent.Z);
			if (!PharaonMeshFit::ApplyFitted(Gun, CannonMeshOverride, BodyFrameExtent, GunLocal, ComposedQ.Rotator()))
			{
				Gun->DestroyComponent();
				continue;
			}
			CannonVisuals.Add(Gun);
		}
	}
}

void APharaonShipPawn::RepairHull(float Amount)
{
	if (Amount <= 0.0f || HullDamage <= 0.0f)
	{
		return;
	}
	HullDamage = FMath::Max(0.0f, HullDamage - Amount);
	UE_LOG(LogPharaon, Log, TEXT("CARPENTER REPORTS - HULL PATCHED, INTEGRITY %.0f%%"),
		GetHullIntegrityPercent());
}

void APharaonShipPawn::ApplyHullDamage(float ReceivedImpulseMagnitude)
{
	HullDamage += FMath::Max(0.0f, ReceivedImpulseMagnitude);
	UE_LOG(LogPharaon, Warning,
		TEXT("MONTE CRISTO HULL HIT - ABSORBED %.0f kN*s, INTEGRITY %.0f%% (%.0f / %.0f)"),
		FMath::Max(0.0f, ReceivedImpulseMagnitude) / 1000.0f, GetHullIntegrityPercent(),
		HullDamage, HullDamageThreshold);

	// Deterministic damage-driven fracture: each time HullDamage crosses the next
	// multiple of (threshold * FracturePerDamageFrac), the next intact part detaches.
	UpdateDamageFractures();
}

float APharaonShipPawn::GetHullIntegrityPercent() const
{
	if (HullDamageThreshold <= 0.0f)
	{
		return 0.0f;
	}
	return FMath::Clamp(100.0f * (1.0f - HullDamage / HullDamageThreshold), 0.0f, 100.0f);
}

// --- Fracture: parts detach as live Box3D bodies -----------------------------

int32 APharaonShipPawn::GetFracturedPartCount() const
{
	int32 Count = 0;
	for (bool b : PartFractured)
	{
		if (b)
		{
			++Count;
		}
	}
	return Count;
}

void APharaonShipPawn::GetPartComponents(int32 PartIndex, TArray<UStaticMeshComponent*>& OutComps) const
{
	OutComps.Reset();
	// Sails are NO LONGER bundled with their mast: a sail leaves ONLY via a direct
	// hit (DetachSail, onto a pivot), so the damage-ladder fracture of a mast must
	// not take its sail with it. Table order is unchanged (0 fore, 1 mizzen, 2 main,
	// 3 wheel, 4 anchor) so the deterministic ladder still maps as before.
	switch (PartIndex)
	{
	case 0: OutComps = { ForeMastMesh }; break;
	case 1: OutComps = { MizzenMastMesh }; break;
	case 2: OutComps = { MainMastMesh }; break;
	case 3: OutComps = { WheelMesh }; break;
	case 4: OutComps = { AnchorMesh, AnchorHolderMesh }; break;
	default: break;
	}
}

TSoftObjectPtr<UStaticMesh> APharaonShipPawn::GetPartBodyMesh(int32 PartIndex) const
{
	switch (PartIndex)
	{
	case 0: return ForeMastMeshOverride;
	case 1: return MizzenMastMeshOverride;
	case 2: return MainMastMeshOverride;
	case 3: return WheelMeshOverride;
	case 4: return AnchorMeshOverride;
	default: return TSoftObjectPtr<UStaticMesh>();
	}
}

bool APharaonShipPawn::IsPartWood(int32 PartIndex) const
{
	// Masts (0..2) and wheel (3) are wood and float; the anchor (4) is iron and sinks.
	return PartIndex >= 0 && PartIndex <= 3;
}

FVector APharaonShipPawn::GetPartHalfExtent(int32 PartIndex) const
{
	switch (PartIndex)
	{
	case 0: case 1: case 2: return FractureMastHalfExtent;
	case 3: return FractureWheelHalfExtent;
	case 4: return FractureAnchorHalfExtent;
	default: return FVector(50.0, 50.0, 50.0);
	}
}

FVector APharaonShipPawn::ComputePartKick(int32 PartIndex, const FVector& BreachDir) const
{
	// Outward direction: the breach normal when supplied (the part flies away from
	// the hit), else radially out from the ship centre through the part. Deterministic.
	FVector Outward = BreachDir;
	Outward.Z = 0.0;
	if (Outward.IsNearlyZero())
	{
		TArray<UStaticMeshComponent*> Comps;
		GetPartComponents(PartIndex, Comps);
		if (Comps.Num() > 0 && Comps[0])
		{
			Outward = Comps[0]->GetComponentLocation() - GetActorLocation();
			Outward.Z = 0.0;
		}
	}
	Outward = Outward.GetSafeNormal();
	if (Outward.IsNearlyZero())
	{
		Outward = GetActorForwardVector();
		Outward.Z = 0.0;
		Outward = Outward.GetSafeNormal();
	}
	return Outward * FractureOutwardKickCmS + FVector(0.0, 0.0, 1.0) * FractureUpKickCmS;
}

int32 APharaonShipPawn::FractureNextIntactPart(bool bMastsOnly, const FVector& BreachDir)
{
	const int32 Last = bMastsOnly ? 2 : (NumShipParts - 1);
	for (int32 i = 0; i <= Last; ++i)
	{
		if (!(PartFractured.IsValidIndex(i) && PartFractured[i]))
		{
			FractureShipPart(i, ComputePartKick(i, BreachDir));
			return i;
		}
	}
	return INDEX_NONE;
}

void APharaonShipPawn::UpdateDamageFractures()
{
	const float Step = HullDamageThreshold * FracturePerDamageFrac;
	if (Step <= 0.0f)
	{
		return;
	}
	const int32 Crossed = FMath::FloorToInt(HullDamage / Step);
	// Each newly crossed multiple detaches the next intact MAST in table order. The
	// wheel + anchor are OFF the ladder now (brief DECKPARTS §1) — they shed only on a
	// direct hit — so the accumulated-damage path is masts-only. The counter advances
	// even when no masts remain, so re-crossing a passed threshold never re-fires.
	while (DamageFracturesTriggered < Crossed)
	{
		++DamageFracturesTriggered;
		FractureNextIntactPart(/*bMastsOnly*/ true, FVector::ZeroVector);
	}
}

FVector APharaonShipPawn::GetPartMountLocal(int32 PartIndex) const
{
	// Body-local mount centre of a fracturable part, from its placement offset (0..2
	// masts, 3 wheel, 4 anchor). Used for the deck-part direct-hit box + hinge pivot.
	switch (PartIndex)
	{
	case 0: return ForeMastOffset;
	case 1: return MizzenMastOffset; // table order: 1 = mizzen
	case 2: return MainMastOffset;   // table order: 2 = main
	case 3: return WheelOffset;
	case 4: return AnchorOffset;
	default: return FVector::ZeroVector;
	}
}

ABox3DBodyActor* APharaonShipPawn::SpawnDetachedPartBody(int32 PartIndex, const FVector& ImpulseDirCmS, bool bHitEvents)
{
	UWorld* World = GetWorld();
	TArray<UStaticMeshComponent*> Comps;
	GetPartComponents(PartIndex, Comps);
	if (!World || Comps.Num() == 0 || !Comps[0])
	{
		return nullptr;
	}

	// World transform of the part (valid even when the art is absent/hidden — the
	// component still carries its body-space offset).
	const FTransform PartXf = Comps[0]->GetComponentTransform();
	const FVector ShipVel = (Body && Body->HasValidBody()) ? Body->GetLinearVelocity() : FVector::ZeroVector;
	const FVector HalfExtent = GetPartHalfExtent(PartIndex);
	const bool bWood = IsPartWood(PartIndex);

	ABox3DBodyActor* Part = World->SpawnActorDeferred<ABox3DBodyActor>(
		ABox3DBodyActor::StaticClass(), PartXf);
	if (!Part)
	{
		return nullptr;
	}
	Part->GetBodyComponent()->BodyType = EBox3DBodyType::Dynamic;
	Part->GetBodyComponent()->bEnableSleep = true;
	// Ship velocity + a deterministic outward+up kick, set before FinishSpawning.
	Part->GetBodyComponent()->InitialLinearVelocity = ShipVel + ImpulseDirCmS;

	// Visual mesh: the part's art fitted to the collision box, else an engine cube
	// scaled to it (debris-style CI fallback). ABox3DBodyActor's body is its own
	// root, so the mesh is visual-only and never auto-derives a shape — collision
	// comes from the explicit box below.
	if (UStaticMeshComponent* Mesh = Part->GetMeshComponent())
	{
		if (!PharaonMeshFit::ApplyFitted(Mesh, GetPartBodyMesh(PartIndex), HalfExtent, FVector::ZeroVector))
		{
			if (UStaticMesh* Cube = FindCube())
			{
				Mesh->SetStaticMesh(Cube);
				Mesh->SetRelativeScale3D(HalfExtent * 2.0 / 100.0);
			}
		}
	}

	// Explicit collision box: wood density < FluidDensity floats, iron density sinks.
	// bHitEvents opts the box into hit/contact events so a hinged part frees on a 2nd hit.
	UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Part);
	Shape->HalfExtent = HalfExtent;
	Shape->Density = bWood ? FractureWoodDensity : FractureIronDensity;
	Shape->Friction = HullFriction;
	Shape->bContactEvents = bHitEvents;
	Shape->bEnableHitEvents = bHitEvents;
	Shape->AttachToComponent(Part->GetBodyComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Shape->RegisterComponent();

	// Wood floats: a buoyancy component bound to the ship's own water surface (same
	// as the deck crates). The iron anchor gets none, so it sinks.
	if (bWood)
	{
		UBox3DBuoyancyComponent* PartBuoyancy = NewObject<UBox3DBuoyancyComponent>(Part);
		PartBuoyancy->SurfaceMode = WaterSurfaceMode;
		PartBuoyancy->WaterLevelZ = WaterLevelZ;
		PartBuoyancy->FluidDensity = FluidDensity;
		PartBuoyancy->AutoSampleGrid = FIntPoint(2, 2);
		PartBuoyancy->LinearDragCoefficient = 4000.0f;
		PartBuoyancy->AngularDragCoefficient = 2000.0f;
		PartBuoyancy->RegisterComponent();
	}

	Part->FinishSpawning(PartXf);
	return Part;
}

void APharaonShipPawn::FractureShipPart(int32 PartIndex, const FVector& ImpulseDirCmS)
{
	if (PartIndex < 0 || PartIndex >= NumShipParts)
	{
		return;
	}
	// Lazy-size the state (FractureShipPart may be driven directly by tests before
	// or independent of BeginPlay).
	if (PartFractured.Num() < NumShipParts)
	{
		PartFractured.Init(false, NumShipParts);
	}
	if (FracturedPartActors.Num() < NumShipParts)
	{
		FracturedPartActors.Init(nullptr, NumShipParts);
	}
	if (PartFractured[PartIndex])
	{
		return; // already detached
	}

	TArray<UStaticMeshComponent*> Comps;
	GetPartComponents(PartIndex, Comps);
	ABox3DBodyActor* Part = SpawnDetachedPartBody(PartIndex, ImpulseDirCmS, /*bHitEvents*/ false);
	if (!Part)
	{
		return;
	}
	const bool bWood = IsPartWood(PartIndex);

	// Hide the cosmetic component(s): the live body has taken their place.
	// bPropagateToChildren=true — a mast carries its sail mesh as an attached
	// child; without propagation a fractured mast leaves its sail floating in
	// place with no mast under it (review finding on b35ced2).
	for (UStaticMeshComponent* M : Comps)
	{
		if (M)
		{
			M->SetVisibility(false, /*bPropagateToChildren*/ true);
		}
	}

	PartFractured[PartIndex] = true;
	FracturedPartActors[PartIndex] = Part;

	// A fractured mast takes its sail with it (hidden above via child propagation):
	// mark that sail detached so its thin hit proxy stops intercepting hull hits —
	// otherwise an invisible sail could later "detach" out of thin air. NOTE the
	// two orderings differ by design history: part table 0=fore/1=MIZZEN/2=MAIN,
	// sail indices 0=fore/1=MAIN/2=MIZZEN (mast-mesh order).
	if (PartIndex >= 0 && PartIndex <= 2)
	{
		const int32 SailIndex = (PartIndex == 0) ? 0 : (PartIndex == 1 ? 2 : 1);
		if (SailDetached.Num() < NumSails)
		{
			SailDetached.Init(false, NumSails);
		}
		if (SailDetached.IsValidIndex(SailIndex))
		{
			SailDetached[SailIndex] = true;
		}
	}

	// Cosmetic hook: tell listeners (HUD event feed) which part just went.
	OnPartFractured.Broadcast(GetPartDisplayName(PartIndex));

	UE_LOG(LogPharaon, Warning,
		TEXT("MONTE CRISTO FRACTURE - PART %d DETACHED (%s), %d/%d PARTS GONE"),
		PartIndex, bWood ? TEXT("WOOD/FLOATS") : TEXT("IRON/SINKS"),
		GetFracturedPartCount(), int32(NumShipParts));
}

// --- Deck parts (wheel/anchor): direct-hit-only, detach on a hinge -----------

int32 APharaonShipPawn::DeckPartIndexAtLocalPoint(const FVector& BodyLocalPointCm) const
{
	// Wheel (3) and anchor (4) only: deterministic point-in-(padded)-box against each
	// still-attached deck part, body-local cm. Mirrors SailIndexAtLocalPoint.
	for (int32 p = 3; p <= 4; ++p)
	{
		if (PartFractured.IsValidIndex(p) && PartFractured[p])
		{
			continue; // already shed — a hit here is on the dangling body
		}
		const FVector Half = GetPartHalfExtent(p) + FVector(DeckPartHitPaddingCm);
		const FVector Rel = BodyLocalPointCm - GetPartMountLocal(p);
		if (FMath::Abs(Rel.X) <= Half.X && FMath::Abs(Rel.Y) <= Half.Y && FMath::Abs(Rel.Z) <= Half.Z)
		{
			return p;
		}
	}
	return INDEX_NONE;
}

void APharaonShipPawn::PinPartToShipWithHinge(ABox3DBodyActor* Part, const FVector& PivotWorld)
{
	if (!Part)
	{
		return;
	}
	// Revolute pin at the mount, hinge axis athwartships (ship right vector) so the
	// part swings fore-aft off the deck edge. The joint component's world transform IS
	// the frame: origin = pivot, local Z = hinge axis. Set the relative pose BEFORE
	// registering so the lazy joint forms with the correct frame on its first attempt.
	FVector Athwart = GetActorRightVector();
	Athwart.Z = 0.0;
	Athwart = Athwart.GetSafeNormal();
	if (Athwart.IsNearlyZero())
	{
		Athwart = FVector(0.0, 1.0, 0.0);
	}
	const FTransform JointWorld(FRotationMatrix::MakeFromZ(Athwart).Rotator(), PivotWorld);
	const FTransform JointRel = JointWorld.GetRelativeTransform(Part->GetActorTransform());

	UBox3DRevoluteJointComponent* Joint = NewObject<UBox3DRevoluteJointComponent>(Part);
	Joint->ConnectedActor = this;     // body B = the ship (body A = this part, the owner)
	Joint->bCollideConnected = false; // a dangling part need not collide the hull
	Joint->AttachToComponent(Part->GetBodyComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Joint->SetRelativeLocationAndRotation(JointRel.GetLocation(), JointRel.GetRotation());
	Joint->RegisterComponent(); // lazy-creates the joint (retries post-step until valid)

	// Second direct hit frees it sooner: a per-part listener cuts the joint on the next
	// strike (reuses the sail hinge listener — it just holds a joint and detaches it).
	UPharaonSailHinge* Hinge = NewObject<UPharaonSailHinge>(this);
	Hinge->Joint = Joint;
	Part->GetBodyComponent()->OnBox3DHit.AddDynamic(Hinge, &UPharaonSailHinge::OnDanglingSailHit);
	DeckPartHinges.Add(Hinge);

	// Auto-break after DeckPartDangleSeconds of sim time (fixed clock; deterministic).
	FDanglingJointBreak Break;
	Break.Joint = Joint;
	Break.SecondsRemaining = FMath::Max(0.0f, DeckPartDangleSeconds);
	DanglingJointBreaks.Add(Break);
}

void APharaonShipPawn::DetachDeckPart(int32 PartIndex, const FVector& ImpactNormal)
{
	if (PartIndex != 3 && PartIndex != 4)
	{
		return; // only the wheel + anchor detach this way
	}
	// Lazy-size (a test may drive DetachDeckPart before BeginPlay's init runs).
	if (PartFractured.Num() < NumShipParts)
	{
		PartFractured.Init(false, NumShipParts);
	}
	if (FracturedPartActors.Num() < NumShipParts)
	{
		FracturedPartActors.Init(nullptr, NumShipParts);
	}
	if (PartFractured[PartIndex])
	{
		return; // already shed
	}

	TArray<UStaticMeshComponent*> Comps;
	GetPartComponents(PartIndex, Comps);
	// Bias the kick along the (horizontal) impact normal so it starts to swing; the
	// hinge keeps it dangling until a 2nd hit or the auto-break timer.
	ABox3DBodyActor* Part = SpawnDetachedPartBody(PartIndex, ComputePartKick(PartIndex, ImpactNormal), /*bHitEvents*/ true);
	if (!Part)
	{
		return;
	}

	// Pin at the part's mount point (its body-local placement centre).
	const FVector PivotWorld = GetActorTransform().TransformPosition(GetPartMountLocal(PartIndex));
	PinPartToShipWithHinge(Part, PivotWorld);

	for (UStaticMeshComponent* M : Comps)
	{
		if (M)
		{
			M->SetVisibility(false, /*bPropagateToChildren*/ true);
		}
	}

	PartFractured[PartIndex] = true;
	FracturedPartActors[PartIndex] = Part;

	OnPartFractured.Broadcast(GetPartDisplayName(PartIndex));
	UE_LOG(LogPharaon, Warning,
		TEXT("MONTE CRISTO DECK PART SHOT AWAY - %s SWINGS FROM ITS MOUNT (DIRECT HIT)"),
		*GetPartDisplayName(PartIndex).ToString());
}

FName APharaonShipPawn::GetPartDisplayName(int32 PartIndex)
{
	// Fixed fracture table order (see FracturePerDamageFrac docs / NumShipParts).
	switch (PartIndex)
	{
	case 0: return FName(TEXT("Fore Mast"));
	case 1: return FName(TEXT("Mizzen Mast"));
	case 2: return FName(TEXT("Main Mast"));
	case 3: return FName(TEXT("Wheel"));
	case 4: return FName(TEXT("Anchor"));
	default: return FName(*FString::Printf(TEXT("Part %d"), PartIndex));
	}
}

// --- Sails: direct-hit-only detach onto a revolute pivot ---------------------

FVector APharaonShipPawn::GetSailShapeCenterLocal(int32 SailIndex) const
{
	// Mast base offset + the sail's ride-height offset (both body-space cm). The
	// cosmetic sail sits on its mast at SailRelativeOffset, so the proxy centres on
	// the cloth. Order: 0 fore, 1 main, 2 mizzen (mast-mesh order).
	switch (SailIndex)
	{
	case 0: return ForeMastOffset + SailRelativeOffset;
	case 1: return MainMastOffset + SailRelativeOffset;
	case 2: return MizzenMastOffset + SailRelativeOffset;
	default: return FVector::ZeroVector;
	}
}

UStaticMeshComponent* APharaonShipPawn::GetSailMeshComponent(int32 SailIndex) const
{
	switch (SailIndex)
	{
	case 0: return ForeSailMesh;
	case 1: return MainSailMesh;
	case 2: return MizzenSailMesh;
	default: return nullptr;
	}
}

UBox3DBoxShapeComponent* APharaonShipPawn::GetSailShapeComponent(int32 SailIndex) const
{
	switch (SailIndex)
	{
	case 0: return ForeSailShape;
	case 1: return MainSailShape;
	case 2: return MizzenSailShape;
	default: return nullptr;
	}
}

TSoftObjectPtr<UStaticMesh> APharaonShipPawn::GetSailMeshOverride(int32 SailIndex) const
{
	switch (SailIndex)
	{
	case 0: return ForeSailMeshOverride;
	case 1: return MainSailMeshOverride;
	case 2: return MizzenSailMeshOverride;
	default: return TSoftObjectPtr<UStaticMesh>();
	}
}

int32 APharaonShipPawn::SailIndexAtLocalPoint(const FVector& BodyLocalPointCm) const
{
	// Deterministic point-in-box against each intact sail proxy (body-local, cm).
	for (int32 s = 0; s < NumSails; ++s)
	{
		if (SailDetached.IsValidIndex(s) && SailDetached[s])
		{
			continue; // already struck off — a hit here is on the dangling body, not this
		}
		const FVector Rel = BodyLocalPointCm - GetSailShapeCenterLocal(s);
		if (FMath::Abs(Rel.X) <= SailShapeHalfExtent.X &&
			FMath::Abs(Rel.Y) <= SailShapeHalfExtent.Y &&
			FMath::Abs(Rel.Z) <= SailShapeHalfExtent.Z)
		{
			return s;
		}
	}
	return INDEX_NONE;
}

void APharaonShipPawn::DetachSail(int32 SailIndex, const FVector& ImpactNormal)
{
	if (SailIndex < 0 || SailIndex >= NumSails)
	{
		return;
	}
	// Lazy-size (a test may drive DetachSail before BeginPlay's init runs).
	if (SailDetached.Num() < NumSails)
	{
		SailDetached.Init(false, NumSails);
	}
	if (DetachedSailActors.Num() < NumSails)
	{
		DetachedSailActors.Init(nullptr, NumSails);
	}
	if (SailDetached[SailIndex])
	{
		return; // already struck off
	}

	UWorld* World = GetWorld();
	UStaticMeshComponent* SailMesh = GetSailMeshComponent(SailIndex);
	if (!World || !SailMesh)
	{
		return;
	}

	// Spawn the sail as a live body at the cloth's current world transform.
	const FTransform SailXf = SailMesh->GetComponentTransform();
	const FVector ShipVel = (Body && Body->HasValidBody()) ? Body->GetLinearVelocity() : FVector::ZeroVector;

	// Small outward+up kick biased along the (horizontal) impact normal so it starts
	// to swing; the pivot keeps it bent on until a second direct hit cuts the joint.
	FVector Kick = ImpactNormal;
	Kick.Z = 0.0;
	Kick = Kick.GetSafeNormal();
	const FVector KickVel = Kick * SailDetachKickCmS + FVector(0.0, 0.0, SailDetachKickCmS);

	ABox3DBodyActor* Sail = World->SpawnActorDeferred<ABox3DBodyActor>(ABox3DBodyActor::StaticClass(), SailXf);
	if (!Sail)
	{
		return;
	}
	Sail->GetBodyComponent()->BodyType = EBox3DBodyType::Dynamic;
	Sail->GetBodyComponent()->bEnableSleep = true;
	Sail->GetBodyComponent()->InitialLinearVelocity = ShipVel + KickVel;

	// Visual: the sail art fitted to the proxy box, else an engine cube (CI fallback).
	if (UStaticMeshComponent* Mesh = Sail->GetMeshComponent())
	{
		if (!PharaonMeshFit::ApplyFitted(Mesh, GetSailMeshOverride(SailIndex), SailShapeHalfExtent, FVector::ZeroVector))
		{
			if (UStaticMesh* Cube = FindCube())
			{
				Mesh->SetStaticMesh(Cube);
				Mesh->SetRelativeScale3D(SailShapeHalfExtent * 2.0 / 100.0);
			}
		}
	}

	// Thin wood/canvas box; wood density floats. Hit + contact events ON so a SECOND
	// direct strike to the dangling sail fires OnBox3DHit (cuts the halyard).
	UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>(Sail);
	Shape->HalfExtent = SailShapeHalfExtent;
	Shape->Density = FractureWoodDensity;
	Shape->Friction = HullFriction;
	Shape->bContactEvents = true;
	Shape->bEnableHitEvents = true;
	Shape->AttachToComponent(Sail->GetBodyComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Shape->RegisterComponent();

	// Buoyancy so the freed canvas/wood floats (same water binding as the hull).
	UBox3DBuoyancyComponent* SailBuoyancy = NewObject<UBox3DBuoyancyComponent>(Sail);
	SailBuoyancy->SurfaceMode = WaterSurfaceMode;
	SailBuoyancy->WaterLevelZ = WaterLevelZ;
	SailBuoyancy->FluidDensity = FluidDensity;
	SailBuoyancy->AutoSampleGrid = FIntPoint(2, 2);
	SailBuoyancy->LinearDragCoefficient = 4000.0f;
	SailBuoyancy->AngularDragCoefficient = 2000.0f;
	SailBuoyancy->RegisterComponent();

	Sail->FinishSpawning(SailXf);

	// Hide the cosmetic sail on the ship: the live body has taken its place.
	SailMesh->SetVisibility(false);

	// Pin the sail to the ship with a revolute joint at its yard (top-centre of the
	// proxy), hinge axis athwartships (ship right vector) so it swings fore-aft. The
	// joint component's world transform IS the joint frame: origin = pivot, local Z =
	// hinge axis (see UBox3DJointComponent). Set the relative pose BEFORE registering
	// so the lazy joint forms with the correct frame on its first attempt.
	const FVector PivotLocal = GetSailShapeCenterLocal(SailIndex) + FVector(0.0, 0.0, SailShapeHalfExtent.Z);
	const FVector PivotWorld = GetActorTransform().TransformPosition(PivotLocal);
	FVector Athwart = GetActorRightVector();
	Athwart.Z = 0.0;
	Athwart = Athwart.GetSafeNormal();
	if (Athwart.IsNearlyZero())
	{
		Athwart = FVector(0.0, 1.0, 0.0);
	}
	const FTransform JointWorld(FRotationMatrix::MakeFromZ(Athwart).Rotator(), PivotWorld);
	const FTransform JointRel = JointWorld.GetRelativeTransform(Sail->GetActorTransform());

	UBox3DRevoluteJointComponent* Joint = NewObject<UBox3DRevoluteJointComponent>(Sail);
	Joint->ConnectedActor = this;     // body B = the ship (body A = this sail, the owner)
	Joint->bCollideConnected = false; // a dangling sail need not collide the hull
	Joint->AttachToComponent(Sail->GetBodyComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Joint->SetRelativeLocationAndRotation(JointRel.GetLocation(), JointRel.GetRotation());
	Joint->RegisterComponent(); // lazy-creates the joint (retries post-step until both bodies valid)

	// "Second hit frees it": a per-sail listener on the dangling sail body's
	// OnBox3DHit destroys this joint on the next direct strike (see UPharaonSailHinge).
	UPharaonSailHinge* Hinge = NewObject<UPharaonSailHinge>(this);
	Hinge->Joint = Joint;
	Sail->GetBodyComponent()->OnBox3DHit.AddDynamic(Hinge, &UPharaonSailHinge::OnDanglingSailHit);
	SailHinges.Add(Hinge);

	SailDetached[SailIndex] = true;
	DetachedSailActors[SailIndex] = Sail;

	static const TCHAR* SailNames[] = { TEXT("Foresail"), TEXT("Mainsail"), TEXT("Mizzensail") };
	OnPartFractured.Broadcast(FName(SailNames[SailIndex]));
	UE_LOG(LogPharaon, Warning, TEXT("MONTE CRISTO SAIL SHOT AWAY - SAIL %d SWINGS FROM THE YARD ON ITS PIVOT"), SailIndex);
}

void UPharaonSailHinge::OnDanglingSailHit(AActor* /*OtherActor*/, FVector /*ImpactPoint*/, FVector /*ImpactNormal*/, float /*ApproachSpeedCmS*/)
{
	// Second direct strike: cut the halyard. Detach() destroys the joint (post-step,
	// event dispatch — safe) so the sail falls free and floats away. Idempotent: once
	// the joint is gone Detach() is a cheap no-op.
	if (Joint)
	{
		Joint->Detach();
		UE_LOG(LogPharaon, Warning, TEXT("SAIL CUT FREE - HALYARD PARTED, CANVAS ON THE WATER"));
	}
}

void APharaonShipPawn::SpawnDamageNumber(const FVector& WorldPoint, int32 Tier, int32 DamageInt)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	APharaonDamageNumber* Number = APharaonDamageNumber::SpawnAtImpact(World, WorldPoint, Tier, DamageInt);
	if (!Number)
	{
		return;
	}

	// Cap the live count: drop stale entries, then destroy the oldest survivors until
	// we are back under the cap (the just-spawned number stays).
	LiveDamageNumbers.RemoveAll([](const TWeakObjectPtr<APharaonDamageNumber>& G) { return !G.IsValid(); });
	LiveDamageNumbers.Add(Number);
	while (LiveDamageNumbers.Num() > MaxDamageNumbers)
	{
		if (APharaonDamageNumber* Oldest = LiveDamageNumbers[0].Get())
		{
			Oldest->Destroy();
		}
		LiveDamageNumbers.RemoveAt(0);
	}
}

APharaonSalvage* APharaonShipPawn::SpawnSalvageCask(const FVector& WorldLoc, const FVector& InitialVelCmS)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	const FTransform Xf(FQuat::Identity, WorldLoc);
	APharaonSalvage* Cask = World->SpawnActorDeferred<APharaonSalvage>(APharaonSalvage::StaticClass(), Xf);
	if (!Cask)
	{
		return nullptr;
	}
	Cask->WaterLevelZ = WaterLevelZ;
	Cask->FluidDensity = FluidDensity;
	Cask->Body->InitialLinearVelocity = InitialVelCmS;
	// Target the first ship that is NOT this one, so a sinking foe's casks feed the
	// player. Left null (auto-find at BeginPlay) when this is the only ship.
	for (TActorIterator<APharaonShipPawn> It(World); It; ++It)
	{
		if (*It && *It != this)
		{
			Cask->TargetShip = *It;
			break;
		}
	}
	Cask->FinishSpawning(Xf);
	return Cask;
}

void APharaonShipPawn::HandleSinkingStateChanged(bool bSinking)
{
	// A sinking ship pays out ammo: eject a deterministic ring of salvage casks, once.
	if (!bSinking || bPaidSinkingSalvage)
	{
		return;
	}
	bPaidSinkingSalvage = true;

	const FVector Center = GetActorLocation();
	const double Radius = double(KeelHalfExtent.Y) * 1.2 + 400.0; // just off the beam
	const double CaskZ = double(WaterLevelZ) + 60.0;
	const FVector ShipVel = (Body && Body->HasValidBody()) ? Body->GetLinearVelocity() : FVector::ZeroVector;
	for (int32 i = 0; i < SinkingSalvageCasks; ++i)
	{
		const double Ang = (2.0 * PI) * (double(i) / double(SinkingSalvageCasks)); // 0/120/240 deg
		const FVector Loc(Center.X + Radius * FMath::Cos(Ang), Center.Y + Radius * FMath::Sin(Ang), CaskZ);
		SpawnSalvageCask(Loc, ShipVel);
	}

	OnSalvageDropped.Broadcast(FName(TEXT("SALVAGE IN THE WATER")));
	UE_LOG(LogPharaon, Warning, TEXT("SHIP FOUNDERING - %d SALVAGE CASKS ADRIFT IN THE WATER"), SinkingSalvageCasks);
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
	if (!FirePortAction)
	{
		FirePortAction = NewObject<UInputAction>(this, TEXT("IA_ShipFirePort"));
		FirePortAction->ValueType = EInputActionValueType::Boolean;
	}
	if (!FireStarboardAction)
	{
		FireStarboardAction = NewObject<UInputAction>(this, TEXT("IA_ShipFireStarboard"));
		FireStarboardAction->ValueType = EInputActionValueType::Boolean;
	}
	if (!FireAtCursorAction)
	{
		FireAtCursorAction = NewObject<UInputAction>(this, TEXT("IA_ShipFireAtCursor"));
		FireAtCursorAction->ValueType = EInputActionValueType::Boolean;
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

	// Broadsides: Q fires the port battery, E the starboard.
	MappingContext->MapKey(FirePortAction, EKeys::Q);
	MappingContext->MapKey(FireStarboardAction, EKeys::E);

	// Cannon-Fodder aim: LMB fires the bearing-selected battery at the cursor.
	MappingContext->MapKey(FireAtCursorAction, EKeys::LeftMouseButton);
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

		// Cannon-Fodder scheme: the cursor is the gunsight. GameAndUI with
		// hide-during-capture off keeps the crosshair visible while clicking;
		// with no focused widget every click still reaches the input actions.
		if (bMouseAimFire)
		{
			PC->SetShowMouseCursor(true);
			PC->DefaultMouseCursor = EMouseCursor::Crosshairs;
			FInputModeGameAndUI Mode;
			Mode.SetHideCursorDuringCapture(false);
			Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			PC->SetInputMode(Mode);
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
		// Started (not Triggered): one salvo per key press; holding Q does not
		// machine-gun the battery — the reload timers gate the cadence anyway.
		EIC->BindAction(FirePortAction, ETriggerEvent::Started, this, &APharaonShipPawn::OnFirePort);
		EIC->BindAction(FireStarboardAction, ETriggerEvent::Started, this, &APharaonShipPawn::OnFireStarboard);
		EIC->BindAction(FireAtCursorAction, ETriggerEvent::Started, this, &APharaonShipPawn::OnFireAtCursor);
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

void APharaonShipPawn::OnFirePort(const FInputActionValue& /*Value*/)
{
	FireBroadside(-1);
}

void APharaonShipPawn::OnFireStarboard(const FInputActionValue& /*Value*/)
{
	FireBroadside(+1);
}

void APharaonShipPawn::OnFireAtCursor(const FInputActionValue& /*Value*/)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !bMouseAimFire)
	{
		return;
	}

	FVector Origin, Dir;
	if (!PC->DeprojectMousePositionToWorld(Origin, Dir) || Dir.Z >= -KINDA_SMALL_NUMBER)
	{
		return; // cursor above the horizon: no water intersection to aim at
	}

	// Intersect the view ray with the water plane at the ship's own waterline —
	// the shared surface both buoyancy and flooding read.
	double PlaneZ = double(WaterLevelZ);
	if (Buoyancy)
	{
		float SimTime = 0.0f;
		if (const UWorld* World = GetWorld())
		{
			if (const UBox3DWorldSubsystem* Sub = World->GetSubsystem<UBox3DWorldSubsystem>())
			{
				SimTime = float(Sub->GetSimTimeSeconds());
			}
		}
		PlaneZ = Buoyancy->GetWaterSurfaceZ(GetActorLocation(), SimTime);
	}

	const double T = (PlaneZ - Origin.Z) / Dir.Z;
	if (T <= 0.0)
	{
		return;
	}
	FireAtWorldLocation(Origin + Dir * T);
}
