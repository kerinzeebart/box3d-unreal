// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DBuoyancyComponent.h" // EBox3DWaterSurfaceMode
#include "GameFramework/Pawn.h"
#include "PharaonShipPawn.generated.h"

class UStaticMeshComponent;
class USpringArmComponent;
class UCameraComponent;
class UBox3DBodyComponent;
class UBox3DBoxShapeComponent;
class UBox3DWorldSubsystem;
class UBox3DFloodingComponent;
class UBox3DDebrisPoolComponent;
class ABox3DBodyActor;
class APharaonCannonball;
class UPharaonResourceComponent;
class UInputMappingContext;
class UInputAction;
struct FInputActionValue;

/** Fired when a hull hit punches a breach. WorldPoint is the impact point (UE
 *  world cm), Tier is the hole size (1 = small, 2 = medium, 3 = large), and
 *  bBelowWaterline is true when the hole sits under the local water surface
 *  (so it actually takes on water). The designer's hook for Niagara splinters,
 *  hull decals and impact audio. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FPharaonHullBreachedSignature, FVector, WorldPoint, int32, Tier, bool, bBelowWaterline);

/**
 * "Operation Pharaon" player-sailable galleon — a Box3D-driven ship whose motion
 * is ENTIRELY emergent from rigid-body forces (no Chaos, no scripted heel).
 *
 * Hull: a compound Box3D body — a long keel box plus a sterncastle, forecastle
 * and a flat helipad box on the sterncastle top, all shape children of the body
 * root. Dimensions are calibrated to the real galleon art (SM_ShipMainBody_00:
 * 58.36 m long, 16.25 m beam), so the collision boxes match the hull the player
 * sees. Every dimension and attach point is a UPROPERTY so a different art pack
 * drops in by resizing, not recoding (see OnConstruction).
 *
 * Physics axes are X-forward: the body's +X is the bow, +Y is starboard, +Z up.
 * The keel box is centred on the body origin and spans ±KeelHalfExtent; the
 * castles sit at the two X-ends, the helipad on the sterncastle top.
 *
 * Visual mesh (ShipMeshOverride): the galleon art's local frame is Y-along-length
 * with the pointy BOW at mesh −Y and its bounds centred at mesh (0, −1222.8,
 * 663.9) cm (asymmetric pivot). To sit that mesh on the X-forward body we apply,
 * on HullMesh, a yaw of +90° (UE left-handed yaw: mesh −Y → pawn +X, so the bow
 * points forward; mesh +Y stern → pawn −X) and a RelativeLocation that maps the
 * mesh bounds centre onto the body origin. Under yaw +90° a mesh-local point
 * (mx,my,mz) lands at pawn (−my, mx, mz), so the bounds centre (0,−1222.8,663.9)
 * would land at (+1222.8, 0, 663.9); RelativeLocation = −that = (−1222.8, 0,
 * −663.9) re-centres it on the origin. Both values are exposed as
 * MeshRelativeRotation / MeshRelativeLocation. When ShipMeshOverride is unset
 * (CI / no galleon assets), placeholder engine cubes scaled to each collision
 * box are shown instead.
 *
 * Flotation: a UBox3DBuoyancyComponent with an explicit wide-base sample grid
 * along the keel. Righting torque is purely geometric — a sample on the low side
 * sinks deeper, gains buoyancy and rights the ship. Nothing fakes roll.
 *
 * Propulsion (all through UBox3DBodyComponent, every fixed step in UpdateSail):
 *   Sail : a scalar sail force = SailSetting * WindStrength * max(0, dot(wind,
 *          forward) + SailStallOffset) directed along the world wind, applied at
 *          MastForcePoint (high above the deck). Sailing downwind is fastest;
 *          pointing into the wind stalls. Because the force acts well above the
 *          centre of mass, a cross-wind component HEELS the ship — the lean is
 *          an emergent couple, not a scripted roll.
 *   Rudder: a yaw torque about the body-up axis, scaled by forward speed so
 *          there is no steerage way at rest and full authority under way,
 *          clamped at MaxRudderTorque. No roll-into-turn term is added; a
 *          symmetric hull develops none, and we do not fake it.
 *
 * Camera: a spring-arm chase cam behind/above that tracks the hull's heading
 * (yaw) but ignores heel/pitch (updated in Tick, not physics).
 *
 * Testability: input handlers set desired-input scalars; UpdateSail() consumes
 * them. Automation drives UpdateSail()/SpawnDeckCargo() directly and never
 * simulates EnhancedInput.
 */
UCLASS()
class BOX3DDEMOS_API APharaonShipPawn : public APawn
{
	GENERATED_BODY()

public:
	APharaonShipPawn();

	virtual void Tick(float DeltaSeconds) override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void PawnClientRestart() override;

	// --- Components ----------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBodyComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Keel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Sterncastle;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Forecastle;

	/** Flat, high-friction landing zone on the sterncastle top. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBoxShapeComponent> Helipad;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DBuoyancyComponent> Buoyancy;

	/** Powder magazine: only the ammo half is used on a sailing hull (fuel is a
	 *  chopper concern). Broadsides consume it; salvage casks restock it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UPharaonResourceComponent> Resources;

	/** Compartment flooding fed by hull breaches. Its 3x2 compartment grid is
	 *  kept aligned 1:1 with the buoyancy sample grid (SampleGridLength x
	 *  SampleGridBeam) so each flooded compartment actually loses displacement. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DFloodingComponent> Flooding;

	/** Pooled, deterministic splinter debris thrown by hull hits (small wooden
	 *  planks/boards/sticks; floats on the water). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DDebrisPoolComponent> Debris;

	/** Second, coarser pool for BIG wreckage (barrels, crates, beams, oars) shed by
	 *  medium/large breaches. Same component class as Debris — the wooden mesh set
	 *  and float flag live on the component, so one class serves both. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UBox3DDebrisPoolComponent> HeavyDebris;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> KeelMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> SterncastleMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> ForecastleMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> HelipadMesh;

	/** Single galleon hull visual, shown only when ShipMeshOverride is set. Carries
	 *  the mesh->body orientation (MeshRelativeRotation / MeshRelativeLocation). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UStaticMeshComponent> HullMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UCameraComponent> Camera;

	// --- Hull geometry (calibrated to SM_ShipMainBody_00; resize for other art) -

	/** Main keel/hull box half-extents (cm). X=half length, Y=half beam,
	 *  Z=half hull depth. (2918,812,484) matches the galleon's 58.36 m x 16.25 m
	 *  hull (keel box spans the mesh X/Y bounds, full 9.68 m tall). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector KeelHalfExtent = FVector(2918.0, 812.0, 484.0);

	/** Fore/stern castle box half-extents (cm), shared by both castles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector SterncastleHalfExtent = FVector(875.0, 569.0, 323.0);

	/** Sterncastle centre in body-local space (cm). Aft (-X), sitting on the deck
	 *  top: X = -(KeelHalf.X - CastleHalf.X), Z = KeelHalf.Z + CastleHalf.Z. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector SterncastleCenter = FVector(-2043.0, 0.0, 807.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector ForecastleHalfExtent = FVector(875.0, 569.0, 323.0);

	/** Forecastle centre in body-local space (cm). Fore (+X), on the deck top. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector ForecastleCenter = FVector(2043.0, 0.0, 807.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector HelipadHalfExtent = FVector(700.0, 500.0, 15.0);

	/** Helipad centre in body-local space (cm); sits on the sterncastle top
	 *  (Z = sterncastle top + helipad half height). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector HelipadCenter = FVector(-2043.0, 0.0, 1145.0);

	// --- Hull visual mesh override -------------------------------------------

	/** Galleon hull mesh, loaded at OnConstruction/BeginPlay and shown on
	 *  HullMesh with MeshRelativeRotation/Location (placeholder cubes hidden).
	 *  Defaults to the showcase art pack's SM_ShipMainBody_00 soft path; where
	 *  that package doesn't exist (CI / no art pack) the load is skipped
	 *  silently and the cubes are shown instead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	TSoftObjectPtr<UStaticMesh> ShipMeshOverride;

	/** HullMesh rotation relative to the body. Default yaw +90° turns the art's
	 *  Y-along-length frame (bow at mesh −Y) so the bow points to pawn +X forward. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FRotator MeshRelativeRotation = FRotator(0.0, 90.0, 0.0);

	/** HullMesh location relative to the body (cm). Default (−1222.8, 0, −663.9)
	 *  re-centres SM_ShipMainBody_00's bounds centre (0,−1222.8,663.9) onto the
	 *  body origin after the yaw. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull")
	FVector MeshRelativeLocation = FVector(-1222.8, 0.0, -663.9);

	/** Keel mass density (kg/m^3). The dominant draft control: lower = floats
	 *  higher. Resting keel submersion ~= (keel mass + superstructure) /
	 *  (FluidDensity * keel volume). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull", meta = (ClampMin = "0"))
	float KeelDensity = 400.0f;

	/** Superstructure (castles + helipad) density (kg/m^3). Kept light so the
	 *  castles add trim, not bulk, to the displacement sum. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull", meta = (ClampMin = "0"))
	float SuperstructureDensity = 150.0f;

	/** Deck/hull friction — grip for deck cargo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull", meta = (ClampMin = "0"))
	float HullFriction = 0.7f;

	/** Helipad friction — keeps a landed chopper from sliding off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Hull", meta = (ClampMin = "0"))
	float HelipadFriction = 1.2f;

	// --- Buoyancy tuning -----------------------------------------------------

	/** How the buoyancy reads the water surface. WaterBody auto-binds to the
	 *  level's WaterBody actor (physics rides the exact rendered waves) and
	 *  silently falls back to the analytic model when none exists (CI, bare
	 *  maps) — so the default is plug-and-play in both worlds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy")
	EBox3DWaterSurfaceMode WaterSurfaceMode = EBox3DWaterSurfaceMode::WaterBody;

	/** Flat resting water height, world Z (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy")
	float WaterLevelZ = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "0"))
	float FluidDensity = 1000.0f;

	/** Total displaced volume (cm^3) fed to the buoyancy component. Live-editor
	 *  validated for this hull at 7.6e9 cm^3 (7600 m^3): with the ~4057 t mass it
	 *  floats at ~half draft. Set explicitly (not auto-derived from the box
	 *  volume) so displacement is decoupled from the collision-box dimensions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "0"))
	float TotalDisplacedVolume = 7.6e9f;

	/** Per-sample linear drag (N per m/s). High values settle bob/surge fast
	 *  (the ship glides to rest instead of bobbing) at the cost of top speed.
	 *  Live-editor validated at 5e5 for this hull. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "0"))
	float BuoyancyLinearDrag = 500000.0f;

	/** Angular drag (N*m per rad/s) — damps roll/pitch/yaw wobble so heel
	 *  settles to a steady lean. Live-editor validated at 2e8 for this hull. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "0"))
	float BuoyancyAngularDrag = 2.0e8f;

	/** Keel sample grid: columns along length (X). More = smoother pitch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "1"))
	int32 SampleGridLength = 3;

	/** Keel sample grid: rows across beam (Y). >=2 gives roll righting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "1"))
	int32 SampleGridBeam = 2;

	/** Fraction of the keel half-extents the sample grid spans (0..1). 1.0 puts
	 *  the outer samples at the keel ends (±KeelHalfExtent), spanning the full
	 *  58 m length for pitch and the full beam for roll righting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy", meta = (ClampMin = "0.1", ClampMax = "1"))
	float SampleSpanFraction = 1.0f;

	/** Body-local Z of the sample plane (cm). Raise to sit the ship deeper
	 *  (more draft); lower to float higher. Fine draft trim. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Buoyancy")
	float SampleDepthLocalZ = 0.0f;

	// --- Sail propulsion -----------------------------------------------------

	/** World wind travel direction (need not be normalised). The ship is driven
	 *  along this vector; a cross-wind component heels it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail")
	FVector WindDirection = FVector(1.0, 0.35, 0.0);

	/** Peak sail drive force at full sheet, in Newtons. Raised from the original
	 *  5.5e6 to 2.0e7 per the live-PIE control diagnosis: the header's first-pass
	 *  drag estimate (~1.6e6 N*s/m -> 8.7 kn) was optimistic; the keel-spanning
	 *  3x2 grid at BuoyancyLinearDrag 5e5 measured a much larger effective drag,
	 *  so 5.5e6 only made ~2.5-2.9 kn in the water ("sails like a barge"). 2.0e7
	 *  targets ~9 kn steady against that measured drag. In arcade helm this force
	 *  drives straight along hull-forward (no point-of-sail term); in sim mode it
	 *  is still scaled by the point-of-sail dot as before. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail", meta = (ClampMin = "0"))
	float WindStrength = 2.0e7f;

	/** Stall offset added to dot(wind,forward): >0 lets a beam reach still draw.
	 *  Pointing into the wind (dot <= -offset) produces zero drive. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail", meta = (ClampMin = "0", ClampMax = "1"))
	float SailStallOffset = 0.3f;

	/** How fast W/S trims the sail in/out (sail-setting units per second). Raised
	 *  0.6 -> 1.4 per the FRACTURE playtest ("controls should feel more snappy and
	 *  reactive"): at 0.6 the sail took ~1.7 s to go from furled to full, so the
	 *  ship answered the throttle sluggishly; 1.4 sheets home in ~0.7 s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail", meta = (ClampMin = "0"))
	float SailTrimRate = 1.4f;

	/** Arcade helm (Cannon-Fodder feel): mouse aims the guns, the ship sails
	 *  around under the crosshair. When true, UpdateSail drives the hull straight
	 *  along its own forward (XY-projected) at SailSetting * WindStrength with NO
	 *  point-of-sail stall term (wind direction no longer gates thrust), and the
	 *  rudder gets an authority floor (ArcadeRudderFloor) so the wheel bites even
	 *  at low speed. The drive still goes in at MastForcePoint through the Box3D
	 *  body, so emergent pitch/heel from the off-CoM couple survives. When false,
	 *  behaviour is byte-for-byte the original sailing-sim (wind-directed drive +
	 *  point-of-sail stall + pure speed-gated rudder) — the no-regression path the
	 *  SailThrustMovesAndHeels / RudderRequiresWay tests pin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail")
	bool bArcadeHelm = true;

	/** Body-local point the sail force is applied at (cm). Height above the deck
	 *  is the heel lever arm: higher = more lean for the same drive. Z=2900 puts
	 *  it at the ~29 m mast head of the real galleon. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Sail")
	FVector MastForcePoint = FVector(0.0, 0.0, 2900.0);

	// --- Rudder --------------------------------------------------------------

	/** Yaw torque per unit rudder, scaled by mass and speed. Turn authority.
	 *  Raised ~37x (with the ~37x hull mass) so the much larger rotational inertia
	 *  of the 58 m hull still answers the helm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Rudder", meta = (ClampMin = "0"))
	float RudderYawGain = 660000.0f;

	/** Forward speed (cm/s) at which the rudder reaches full authority. Below
	 *  it, authority scales down linearly — no steerage way at rest. Lowered
	 *  300 -> 150 per the control diagnosis: at the sluggish measured top speed
	 *  the old 300 pinned the helm near ~43% authority, so a lower full-authority
	 *  speed lets the ship answer the wheel much sooner. Lowered again 150 -> 100 for
	 *  the FRACTURE "snappy and reactive" pass: full rudder authority now arrives at
	 *  cruising way instead of only near top speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Rudder", meta = (ClampMin = "1"))
	float RudderFullSpeedCmS = 100.0f;

	/** Arcade-helm rudder authority floor [0,1]: in arcade mode the speed-gated
	 *  factor is raised to at least this, so the wheel bites even at low way (the
	 *  Cannon-Fodder "turn on a dime" feel). Ignored when bArcadeHelm is false.
	 *  Raised 0.6 -> 0.85 for the FRACTURE "snappy and reactive" pass: the wheel now
	 *  bites hard immediately, so the ship turns crisply the instant you press A/D
	 *  even from a standstill, rather than easing in with way. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Rudder", meta = (ClampMin = "0", ClampMax = "1"))
	float ArcadeRudderFloor = 0.85f;

	/** Absolute clamp on rudder yaw torque (UE units, kg*cm^2/s^2). Scaled up with
	 *  RudderYawGain*Mass so it sits above the nominal full-helm torque (~2.7e12
	 *  at 4057 t) and only caps runaway, not normal steering. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Rudder", meta = (ClampMin = "0"))
	float MaxRudderTorque = 5.5e12f;

	// --- Broadside battery ---------------------------------------------------

	/** Guns per side. Each round fired is a separate Box3D bullet body. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns", meta = (ClampMin = "1"))
	int32 NumGunsPerSide = 3;

	/** Fraction of the keel half-length the battery spreads across (gunports are
	 *  evenly spaced over [-f, +f] * KeelHalfExtent.X amidships). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns", meta = (ClampMin = "0", ClampMax = "1"))
	float GunSpanFraction = 0.5f;

	/** Gun-deck height in body-local Z, cm. Above the waterline, below the
	 *  castles — and every broadside recoils at this height, which is what makes
	 *  the hull visibly heel away from her own salvo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns")
	float GunDeckLocalZ = 640.0f;

	/** Extra outboard clearance between the beam and a spawned round, cm (keeps
	 *  the ball's sphere from starting inside the keel box). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns", meta = (ClampMin = "0"))
	float GunMuzzleOutboardOffset = 60.0f;

	/** Muzzle speed, cm/s (60 m/s — period round shot, ranged for the skiff
	 *  spawn radius). The round also inherits the ship's own velocity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns", meta = (ClampMin = "0"))
	float MuzzleSpeedCmS = 6000.0f;

	/** Barrel elevation above the horizontal, degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns", meta = (ClampMin = "0", ClampMax = "45"))
	float MuzzleElevationDegrees = 10.0f;

	/** Seconds a side's crews need to reload after firing. Independent per side
	 *  — a rolling port/starboard rhythm is the intended cadence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns", meta = (ClampMin = "0"))
	float BroadsideReloadSeconds = 4.0f;

	/** Round-shot radius, cm (forwarded to each spawned APharaonCannonball). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns", meta = (ClampMin = "1"))
	float CannonBallRadius = 15.0f;

	/** Round-shot density, kg/m^3 (~99 kg per ball at the default radius). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns", meta = (ClampMin = "0"))
	float CannonBallDensity = 7000.0f;

	/** Deck-gun visual (SM_Cannon_00 from the art pack when present). Purely
	 *  cosmetic; one instance is placed inboard of each gunport. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns")
	TSoftObjectPtr<UStaticMesh> CannonMeshOverride;

	/** Box each deck-gun visual is fitted into (X along the barrel), cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns")
	FVector CannonVisualHalfExtent = FVector(140.0, 55.0, 70.0);

	/** Extra rotation applied to the cannon mesh before it is yawed outboard
	 *  (art packs disagree on which axis a barrel points along). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns")
	FRotator CannonMeshRelativeRotation = FRotator::ZeroRotator;

	// --- Camera --------------------------------------------------------------

	/** Chase-cam pitch (deg). Lowered -35 -> -28 for the FRACTURE "closer camera"
	 *  pass: a flatter, lower angle sits nearer the water so hull impacts and
	 *  floating debris read clearly instead of being viewed top-down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Camera")
	float CameraPitchDegrees = -28.0f;

	/** Chase-cam spring-arm length (cm). Brought in 8000 -> 5000 (~37% nearer) for
	 *  the FRACTURE playtest ("make the camera closer to see the cool physics"): the
	 *  breach splinters, wreckage and heel are now legible at combat range. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Camera", meta = (ClampMin = "0"))
	float CameraDistance = 5000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Camera", meta = (ClampMin = "0"))
	float CameraLagSpeed = 3.0f;

	// --- Deck cargo ----------------------------------------------------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Cargo")
	FVector CrateHalfExtent = FVector(60.0, 60.0, 60.0);

	/** Crate density (kg/m^3). Below FluidDensity so an overboard crate floats
	 *  at (density/FluidDensity) submersion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Cargo", meta = (ClampMin = "0"))
	float CrateDensity = 400.0f;

	/** Crate friction — high so cargo genuinely rides the deck and shifts only
	 *  under hard heel/turns. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Cargo", meta = (ClampMin = "0"))
	float CrateFriction = 0.8f;

	// --- Input assets (optional designer overrides) --------------------------
	// Left null => the pawn builds equivalents in C++ at construction.

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputMappingContext> MappingContext;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> SheetAction;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> RudderAction;

	/** Q: fire the port broadside. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> FirePortAction;

	/** E: fire the starboard broadside. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> FireStarboardAction;

	/** LMB: fire the mouse-aim battery at the cursor (Cannon-Fodder). The cursor
	 *  is deprojected onto the water plane and handed to FireAtWorldLocation,
	 *  which picks the battery by bearing and solves each gun's elevation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	TObjectPtr<UInputAction> FireAtCursorAction;

	/** Show the mouse cursor and enable LMB fire-at-cursor when possessed by a
	 *  player (the Cannon-Fodder control scheme: mouse aims, WASD sails). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Input")
	bool bMouseAimFire = true;

	// --- Sailing API (also the automation entry points) ----------------------

	/** Set the raw sheet axis, [-1,1]: +1 trims sail IN, -1 eases OUT. Integrated
	 *  by UpdateSail into SailSetting. */
	void SetSheetInput(float In) { SheetInput = FMath::Clamp(In, -1.0f, 1.0f); }

	/** Directly set the sail setting, [0,1] (test entry point). */
	void SetSailSetting(float In) { SailSetting = FMath::Clamp(In, 0.0f, 1.0f); }

	float GetSailSetting() const { return SailSetting; }

	/** Set the rudder axis, [-1,1] (starboard/right positive). */
	void SetRudderInput(float In) { RudderInput = FMath::Clamp(In, -1.0f, 1.0f); }

	/** Horizontal speed over water, in knots. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Sail")
	float GetSpeedKnots() const;

	/** World location of the helipad landing surface (its top face centre). */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Deck")
	FVector GetHelipadWorldLocation() const;

	/** Apply one fixed step of sail + rudder forces. Called from Tick; automation
	 *  calls it directly (once per fixed step). Virtual so an AI hull
	 *  (APharaonEnemyShip) can inject its steering/firing on the SAME fixed-step
	 *  entry point (never a separate Tick path). */
	virtual void UpdateSail(float DeltaSeconds);

	/** Spawn Count friction-stacked crate bodies resting on the deck between the
	 *  castles. Crates carry buoyancy components so they float if they go
	 *  overboard. Returns the number actually spawned. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Deck")
	int32 SpawnDeckCargo(int32 Count);

	// --- Broadside battery (also the automation entry points) -----------------

	/** Fire every loaded gun on one side (+1 starboard, -1 port). Each round is
	 *  a real ~100 kg Box3D bullet body at MuzzleSpeed, and Newton is not
	 *  cheated: the hull absorbs each round's full launch momentum at its
	 *  gunport, so a full broadside visibly heels the ship away from the salvo.
	 *  Consumes one ammo per gun (rounds stop when the magazine runs dry) and
	 *  arms that side's reload timer. Returns rounds actually fired. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Guns")
	int32 FireBroadside(int32 Side);

	/** Mouse-aim fire (Cannon-Fodder): pick the port/starboard battery whose beam
	 *  the WorldTarget lies off (target left of hull-forward -> port, right ->
	 *  starboard; see SelectFiringSide), then fire that side with a per-gun
	 *  BALLISTIC elevation solve so each round splashes at the target's horizontal
	 *  range on the water plane. Shares FireBroadside's reload/ammo/recoil
	 *  plumbing exactly (one ammo per gun, that side's reload armed, the hull
	 *  recoils at each gunport). Elevation is the low-arc solution for the CURRENT
	 *  MuzzleSpeedCmS, clamped to 45 deg; if the target is past GetMaxGunRangeCm()
	 *  the guns fire at 45 deg (max range) and this still returns true. Unlike
	 *  FireBroadside the aimed round does NOT inherit ship velocity, so the shot
	 *  goes where you aim regardless of the ship's way. Returns true iff >=1 round
	 *  fired (false when that side is reloading or the magazine is dry). */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Guns")
	bool FireAtWorldLocation(FVector WorldTarget);

	/** World centroid of the muzzles on the side that FireAtWorldLocation WOULD
	 *  fire at this target — for a controller crosshair / range UI. Pure query,
	 *  no side effects. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Guns")
	FVector GetAimSideMuzzleCentroid(FVector WorldTarget) const;

	/** Max horizontal splash range of a round, cm, for the current MuzzleSpeedCmS
	 *  and world gravity. From an elevated gun deck of height h above the water the
	 *  optimal-angle range is (v/g)*sqrt(v^2 + 2 g h); with the defaults
	 *  (v=6000 cm/s, g~980 cm/s^2, h~=GunDeckLocalZ) that is ~373 m, comfortably
	 *  past the ~60 m skiff spawn radius. Targets beyond this are fired at 45 deg. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Guns")
	float GetMaxGunRangeCm() const;

	/** Seconds until the given side (+1 starboard, -1 port) can fire again. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Guns")
	float GetReloadRemaining(int32 Side) const
	{
		return Side >= 0 ? StarboardReloadRemaining : PortReloadRemaining;
	}

	/** Gunport position in body-local space (GunIndex in [0, NumGunsPerSide),
	 *  Side +1 starboard / -1 port). Exposed for tests and HUD markers. */
	FVector GetGunportLocal(int32 GunIndex, int32 Side) const;

	// --- Damage / survival (the Monte Cristo's condition) --------------------

	/** Accumulated hull damage past which the ship is lost, in received-impulse
	 *  units (kg*cm/s). Raised 1.0e7 -> 2.5e7 per the control diagnosis: a skiff
	 *  ram books ~3e6, so the old threshold sank her in ~3.3 rams (unwinnable by
	 *  wave 2 while you learn to aim); 2.5e7 is ~8 rams — survivable while the
	 *  player finds the range. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "1"))
	float HullDamageThreshold = 2.5e7f;

	/** Running total of the impulse magnitude the hull has absorbed (kg*cm/s). */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Pharaon|Damage")
	float HullDamage = 0.0f;

	/** Combat-juice exaggeration of a RECEIVED projectile/ram hit. On top of the
	 *  real momentum the solver already transfers through the contact, HandleHullHit
	 *  dumps an extra impulse of magnitude
	 *      (HitImpulseScale - 1) * MassProxyKg * ApproachSpeedCmS   [kg*cm/s]
	 *  at the impact point, directed along +ImpactNormal — the FBox3DHitSignature
	 *  normal points away from the impactor and INTO this hull (see its contract),
	 *  i.e. the knock-back direction, so the hull visibly rocks/heels AWAY from the
	 *  incoming round rather than being nudged into it. Off-centre application (the
	 *  hit lands above/below the CoM) turns the extra impulse into emergent heel.
	 *  MassProxyKg and ApproachSpeedCmS are both physically bounded, so the extra
	 *  impulse is bounded and deterministic. HitImpulseScale = 1.0 means NO extra
	 *  impulse (the pure Newtonian contact is left untouched); the [1.5, 2.5]
	 *  band is the intended feel range. Values below 1.0 are treated as 1.0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "1"))
	float HitImpulseScale = 2.0f;

	// --- Breach tiers (impact energy proxy = ApproachSpeedCmS) ----------------
	// A hit slower than BreachSpeedSmall does no structural damage (fenders, wake
	// slaps, a crate nudging the rail). At or above each threshold a hole of the
	// matching area is punched and that tier's splinter count is thrown.

	/** Closing speed (cm/s) at/above which a hit punches a SMALL hole. Below it,
	 *  no breach. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	float BreachSpeedSmall = 800.0f;

	/** Closing speed (cm/s) at/above which a hit punches a MEDIUM hole. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	float BreachSpeedMedium = 2000.0f;

	/** Closing speed (cm/s) at/above which a hit punches a LARGE hole. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	float BreachSpeedLarge = 4000.0f;

	/** Small/medium/large breach hole areas fed to the flooding model (cm^2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	float BreachAreaSmallCm2 = 150.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	float BreachAreaMediumCm2 = 500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	float BreachAreaLargeCm2 = 1200.0f;

	/** Small/medium/large SPLINTER chunk counts thrown by a breach. Raised
	 *  4/8/12 -> 6/12/18 for the FRACTURE playtest ("more damage bits fracture off"):
	 *  the whole point of this pass is more visible wood at combat camera range. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	int32 BreachDebrisSmall = 6;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	int32 BreachDebrisMedium = 12;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	int32 BreachDebrisLarge = 18;

	/** Small/medium/large BIG-piece (barrels/crates/beams) counts thrown from the
	 *  HeavyDebris pool by a breach. Tier 1 stays splinters-only (0); a medium hit
	 *  sheds 1 heavy piece, a large hit 3 — the "wood fractures off" reads at range. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	int32 HeavyDebrisSmall = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	int32 HeavyDebrisMedium = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	int32 HeavyDebrisLarge = 3;

	/** Number of hull breaches recorded this session (each hull hit past
	 *  BreachSpeedSmall books one). Exposed for HUD/QA. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Pharaon|Damage")
	int32 HullBreachCount = 0;

	UFUNCTION(BlueprintCallable, Category = "Pharaon|Damage")
	int32 GetHullBreachCount() const { return HullBreachCount; }

	/** Fired whenever a hull hit punches a breach (the designer's cosmetic hook). */
	UPROPERTY(BlueprintAssignable, Category = "Pharaon|Damage")
	FPharaonHullBreachedSignature OnHullBreached;

	/** Book damage from an absorbed impulse magnitude (kg*cm/s). Thematic log. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Damage")
	void ApplyHullDamage(float ReceivedImpulseMagnitude);

	UFUNCTION(BlueprintCallable, Category = "Pharaon|Damage")
	float GetHullDamage() const { return HullDamage; }

	/** Undo hull damage (salvage carpenter). Clamped at fully repaired. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Damage")
	void RepairHull(float Amount);

	/** Hull integrity as a percentage [0..100]. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Damage")
	float GetHullIntegrityPercent() const;

	/** Deck-cargo bodies spawned by SpawnDeckCargo, tracked so the game mode can
	 *  count how many have gone overboard. */
	const TArray<TWeakObjectPtr<ABox3DBodyActor>>& GetDeckCargo() const { return DeckCargo; }

protected:
	virtual void BeginPlay() override;

private:
	UBox3DWorldSubsystem* GetSubsystem() const;
	void ApplyHullDimensions();
	/** Show ShipMeshOverride on HullMesh (loaded, oriented) and hide the cubes,
	 *  or show the placeholder cubes when no override is set. */
	void ApplyShipMesh();
	void ConfigureBuoyancy();
	void BuildDefaultInput();
	void UpdateCamera();
	ABox3DBodyActor* SpawnCrate(const FVector& LocalCenter);

	/** Shared broadside core for FireBroadside (bBallistic=false, fixed elevation,
	 *  inherits ship velocity) and FireAtWorldLocation (bBallistic=true, per-gun
	 *  elevation solve toward WorldTarget, no inherited velocity). Handles the
	 *  reload gate, per-gun ammo, round spawn and Newtonian recoil identically for
	 *  both. Returns rounds actually fired. */
	int32 FireSalvo(int32 Side, bool bBallistic, const FVector& WorldTarget);
	/** Pick the battery for a world target: +1 starboard, -1 port. Handedness:
	 *  the hull's right vector is body +Y = starboard, so dot(target-here, right)
	 *  >= 0 means the target is off the starboard beam; < 0 means it is to port
	 *  (left of hull-forward). Purely UE-space (no Box3D conversion). */
	int32 SelectFiringSide(const FVector& WorldTarget) const;
	/** World-space muzzle-velocity direction (unit) for a ballistic round from
	 *  MuzzleWorld to WorldTarget: aim horizontally at the target and add the
	 *  low-arc elevation from SolveElevationRad. Uses world up/horizontal (the
	 *  round is a free projectile), so hull heel does not corrupt the aim. */
	FVector ComputeBallisticMuzzleDir(const FVector& MuzzleWorld, const FVector& WorldTarget) const;
	/** Low-arc launch elevation (radians) so a projectile of speed v (cm/s) from
	 *  height h (cm above the target plane) splashes at horizontal range R (cm)
	 *  under gravity g (cm/s^2). Returns 45 deg when R is beyond max range. */
	static double SolveElevationRad(double R, double h, double v, double g);
	/** Gravity magnitude (cm/s^2) from the same source the subsystem/buoyancy use
	 *  (UWorld::GetGravityZ); 980 fallback if the world is gone. */
	double GetGravityCmS2() const;
	/** Place (or clear) the cosmetic deck guns at the gunports. Runs from
	 *  OnConstruction; a no-op wherever the art pack is absent. */
	void RebuildCannonVisuals();

	/** Body->OnBox3DHit listener: derive the breach tier from the closing speed,
	 *  punch the hole into the flooding model, throw splinter debris, book the
	 *  impulse on the existing damage meter and broadcast OnHullBreached. Runs
	 *  post-step (event dispatch), so AddBreach/SpawnBurst are safe here; it never
	 *  destroys an actor. */
	UFUNCTION()
	void HandleHullHit(AActor* OtherActor, FVector ImpactPoint, FVector ImpactNormal, float ApproachSpeedCmS);

	// Enhanced Input callbacks.
	void OnSheet(const FInputActionValue& Value);
	void OnRudder(const FInputActionValue& Value);
	void OnFirePort(const FInputActionValue& Value);
	void OnFireStarboard(const FInputActionValue& Value);
	void OnFireAtCursor(const FInputActionValue& Value);

	// Desired-input state.
	float SheetInput = 0.0f;   // raw W/S axis
	float SailSetting = 0.0f;  // integrated sail setting [0,1]
	float RudderInput = 0.0f;

	// Per-side reload clocks, ticked down in UpdateSail (the fixed step).
	float PortReloadRemaining = 0.0f;
	float StarboardReloadRemaining = 0.0f;

	bool bLoggedUnderway = false;
	float KnotsLogAccumulator = 0.0f;

	// Deck cargo spawned via SpawnDeckCargo, tracked for the loss condition.
	TArray<TWeakObjectPtr<ABox3DBodyActor>> DeckCargo;

	// Cosmetic deck-gun meshes, rebuilt by RebuildCannonVisuals.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> CannonVisuals;
};
