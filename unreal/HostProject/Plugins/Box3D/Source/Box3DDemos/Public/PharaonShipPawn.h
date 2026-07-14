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
class UBox3DRevoluteJointComponent;
class UBox3DWorldSubsystem;
class UBox3DFloodingComponent;
class UBox3DDebrisPoolComponent;
class ABox3DBodyActor;
class APharaonCannonball;
class APharaonDamageNumber;
class APharaonSalvage;
class UPharaonResourceComponent;
class UPharaonSinkMeterComponent;
class UInputMappingContext;
class UMaterialInterface;
class UInputAction;
struct FInputActionValue;

/** Fired when a hull hit punches a breach. WorldPoint is the impact point (UE
 *  world cm), Tier is the hole size (1 = small, 2 = medium, 3 = large), and
 *  bBelowWaterline is true when the hole sits under the local water surface
 *  (so it actually takes on water). The designer's hook for Niagara splinters,
 *  hull decals and impact audio. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FPharaonHullBreachedSignature, FVector, WorldPoint, int32, Tier, bool, bBelowWaterline);

/** Fired when a cosmetic ship part (mast/wheel/anchor) fractures off and detaches
 *  as a live Box3D body. PartName is the human-readable part label (e.g. "Main
 *  Mast", "Anchor") for a HUD event feed / kill log. Cosmetic hook only. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPharaonPartFracturedSignature, FName, PartName);

/** Fired when the ship drops salvage into the water — either the 3-cask payout when
 *  she starts sinking or a single cask ejected by a big (tier-3) breach. Reason is a
 *  short HUD-feed label ("SALVAGE IN THE WATER" / "CARGO OVERBOARD"). Cosmetic hook. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPharaonSalvageDroppedSignature, FName, Reason);

/**
 * Cuts a dangling sail's halyard on its SECOND direct hit. A sail struck by a
 * cannonball detaches as a live Box3D body pinned to the ship by a revolute joint
 * (it swings fore-aft from its yard); this listener is bound to that sail body's
 * OnBox3DHit, so a further direct strike destroys the joint and the sail falls
 * free to float away. Deterministic and event-driven — no timers; Detach() runs
 * post-step (event dispatch), where destroying a joint is safe.
 */
UCLASS()
class UPharaonSailHinge : public UObject
{
	GENERATED_BODY()

public:
	/** The revolute joint pinning the sail to the mast; destroyed on the next hit. */
	UPROPERTY()
	TObjectPtr<UBox3DRevoluteJointComponent> Joint;

	/** Bound to the dangling sail body's OnBox3DHit — a second direct hit frees it. */
	UFUNCTION()
	void OnDanglingSailHit(AActor* OtherActor, FVector ImpactPoint, FVector ImpactNormal, float ApproachSpeedCmS);
};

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

	/** Floating flood-to-sink meter that hovers over the hull and fills as she
	 *  founders. Screen-space, auto-hides while dry. Cosmetic. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon")
	TObjectPtr<UPharaonSinkMeterComponent> SinkMeter;

	/** Height (cm) above the body origin at which the sink meter floats. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon", meta = (ClampMin = "0"))
	float SinkMeterHeightCm = 900.0f;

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

	/** Ship-local opaque deck insert that prevents translucent custom-water meshes
	 *  from drawing through the open hull. It moves with the Box3D hull and is
	 *  shared by player and enemy ships. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Water")
	TObjectPtr<UStaticMeshComponent> WaterExclusionMask;

	/** Body-local half extent of the water exclusion deck insert. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Water")
	FVector WaterExclusionHalfExtent = FVector(1500.0, 600.0, 8.0);

	/** Body-local centre of the water exclusion proxy. Its top should remain just
	 *  above the largest rendered wave while staying inside the hull sides. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Water")
	FVector WaterExclusionCenter = FVector(0.0, 0.0, 220.0);

	/** Showcase deck material; package-safe and optional for HostProject/CI. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Water")
	TSoftObjectPtr<UMaterialInterface> WaterExclusionMaterialOverride;

	// --- Cosmetic ship parts (masts, sails, wheel, anchor). Attached to Body in
	//     BODY space (X-forward); pack-safe (hidden when the art pack is absent,
	//     no engine-cube fallback). Each detaches as a live Box3D body on fracture.
	//     Sails attach to their MAST component so they detach with the mast. ---

	/** Foremast (SM_ShipMast_00), stepped forward on the deck. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UStaticMeshComponent> ForeMastMesh;

	/** Mainmast (SM_ShipMast_01), amidships. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UStaticMeshComponent> MainMastMesh;

	/** Mizzenmast (SM_ShipMast_02), stepped aft. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UStaticMeshComponent> MizzenMastMesh;

	/** Foresail (SM_ShipSail_00), attached to the foremast. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UStaticMeshComponent> ForeSailMesh;

	/** Mainsail (SM_ShipSail_Open), attached to the mainmast. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UStaticMeshComponent> MainSailMesh;

	/** Mizzensail (SM_ShipSail_01), attached to the mizzenmast. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UStaticMeshComponent> MizzenSailMesh;

	/** Ship's wheel (SM_ShipWheel_00) on the sterncastle deck. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UStaticMeshComponent> WheelMesh;

	/** Anchor (SM_Anchor_00) on the port bow flank — iron, SINKS when it detaches. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UStaticMeshComponent> AnchorMesh;

	/** Anchor holder/cathead (SM_AnchorHolder_00), beside the anchor. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UStaticMeshComponent> AnchorHolderMesh;

	// --- Sail collision proxies. Thin, near-massless box shapes on the ship body,
	//     one per sail, so a cannonball crossing a sail raises a hit whose
	//     ImpactPoint lands inside that sail's bounds — the signal for a DIRECT sail
	//     hit (cloth), distinct from a hull hit. bContactEvents + bEnableHitEvents on;
	//     tiny density so hull mass/draft do not shift. Indices: 0 fore, 1 main,
	//     2 mizzen (mast-mesh order). ---

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UBox3DBoxShapeComponent> ForeSailShape;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UBox3DBoxShapeComponent> MainSailShape;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Parts")
	TObjectPtr<UBox3DBoxShapeComponent> MizzenSailShape;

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

	// --- Ship-part meshes + placement (all pack-safe soft paths; offsets are
	//     BODY-space, X-forward, cm, eyeballable in the editor without recompiling) -

	/** Foremast mesh (default /Game/PharaonAssets/Meshes/Ship/SM_ShipMast_00). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	TSoftObjectPtr<UStaticMesh> ForeMastMeshOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	TSoftObjectPtr<UStaticMesh> MainMastMeshOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	TSoftObjectPtr<UStaticMesh> MizzenMastMeshOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	TSoftObjectPtr<UStaticMesh> ForeSailMeshOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	TSoftObjectPtr<UStaticMesh> MainSailMeshOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	TSoftObjectPtr<UStaticMesh> MizzenSailMeshOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	TSoftObjectPtr<UStaticMesh> WheelMeshOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	TSoftObjectPtr<UStaticMesh> AnchorMeshOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	TSoftObjectPtr<UStaticMesh> AnchorHolderMeshOverride;

	/** Foremast base, body-local (cm). Default steps it forward ~+0.30*KeelHalf.X,
	 *  base at the deck top (+KeelHalf.Z). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FVector ForeMastOffset = FVector(875.0, 0.0, 484.0);

	/** Mainmast base amidships, on the deck top. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FVector MainMastOffset = FVector(0.0, 0.0, 484.0);

	/** Mizzenmast base aft (~-0.32*KeelHalf.X), on the deck top. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FVector MizzenMastOffset = FVector(-934.0, 0.0, 484.0);

	/** Ship's wheel on the sterncastle deck (body-local, cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FVector WheelOffset = FVector(-2043.0, 0.0, 1145.0);

	/** Anchor on the port bow flank (body-local, cm; port is -Y, bow is +X). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FVector AnchorOffset = FVector(2188.0, -812.0, 200.0);

	/** Sail offset relative to its MAST component (cm), so each sail rides its mast. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FVector SailRelativeOffset = FVector(0.0, 0.0, 1400.0);

	/** Anchor-holder offset relative to the ANCHOR component (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FVector AnchorHolderRelativeOffset = FVector(0.0, 60.0, 0.0);

	/** Half extents (cm) of each sail's thin collision proxy: X = half fore-aft
	 *  span of the cloth, Y = half thickness (athwartships — a broadside round
	 *  punches through this thin axis), Z = half height. Wide/tall enough that a
	 *  ball through the sail area registers; thin enough it barely stops the round. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FVector SailShapeHalfExtent = FVector(500.0, 12.0, 700.0);

	/** Density (kg/m^3) of a sail collision proxy. DELIBERATELY near-zero so the
	 *  three sail shapes add no measurable mass or draft to the compound hull body
	 *  (guards Box3D.Pharaon.ShipFloatsUpright's draft band). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts", meta = (ClampMin = "0"))
	float SailShapeDensity = 0.1f;

	/** Outward+up kick (cm/s) added to a directly-hit sail as it detaches, biased
	 *  along the impact normal. Small — the sail mostly hangs from its pivot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts", meta = (ClampMin = "0"))
	float SailDetachKickCmS = 150.0f;

	/** Per-part-type local rotation of the mesh asset in its own frame (art packs
	 *  disagree on which axis a part points along). Defaults are sensible; tune in
	 *  the editor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FRotator MastMeshRelativeRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FRotator SailMeshRelativeRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FRotator WheelMeshRelativeRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Parts")
	FRotator AnchorMeshRelativeRotation = FRotator::ZeroRotator;

	// --- Fracture: parts detach as live Box3D bodies under damage ------------

	/** Fraction of HullDamageThreshold between successive part fractures: every time
	 *  accumulated HullDamage crosses the next multiple of
	 *  (HullDamageThreshold * FracturePerDamageFrac), the next intact part in table
	 *  order (0 fore mast, 1 mizzen mast, 2 main mast, 3 wheel, 4 anchor) detaches.
	 *  Deterministic, no RNG. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture", meta = (ClampMin = "0.01", ClampMax = "1"))
	float FracturePerDamageFrac = 0.18f;

	/** Outward (from ship centre / breach) kick speed added to a detached part, cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture", meta = (ClampMin = "0"))
	float FractureOutwardKickCmS = 500.0f;

	/** Upward kick speed added to a detached part, cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture", meta = (ClampMin = "0"))
	float FractureUpKickCmS = 350.0f;

	/** Density of a WOOD part's collision box (kg/m^3). Below FluidDensity so the
	 *  detached mast/sail/wheel floats and bobs (like the deck crates). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture", meta = (ClampMin = "0"))
	float FractureWoodDensity = 400.0f;

	/** Density of the IRON anchor's collision box (kg/m^3). Above FluidDensity and
	 *  with no buoyancy component, so it sinks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture", meta = (ClampMin = "0"))
	float FractureIronDensity = 7800.0f;

	/** Collision-box half extents (cm) of a detached MAST (+its sail) body. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture")
	FVector FractureMastHalfExtent = FVector(80.0, 80.0, 1400.0);

	/** Collision-box half extents (cm) of the detached WHEEL body. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture")
	FVector FractureWheelHalfExtent = FVector(120.0, 30.0, 120.0);

	/** Collision-box half extents (cm) of the detached ANCHOR (+holder) body. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture")
	FVector FractureAnchorHalfExtent = FVector(90.0, 40.0, 130.0);

	/** Padding (cm) added to a deck part's half extents when testing whether a hull
	 *  hit's impact point lands ON that part (wheel/anchor direct-hit detection),
	 *  mirroring the sail proxy test. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture", meta = (ClampMin = "0"))
	float DeckPartHitPaddingCm = 60.0f;

	/** Sim seconds a directly-knocked wheel/anchor dangles from its revolute mount
	 *  before the joint auto-breaks and it falls free (a second direct hit frees it
	 *  sooner). Advanced on the fixed sim clock — deterministic. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture", meta = (ClampMin = "0"))
	float DeckPartDangleSeconds = 4.0f;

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

	/** Aimed fire (FireAtWorldLocation) designates a target and the deck guns SLEW to
	 *  it before firing rather than firing instantly: each gun trains toward its
	 *  per-gun ballistic solution at this rate (deg/s). Deterministic — the trained
	 *  state advances on the fixed sim clock, not render tick. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns", meta = (ClampMin = "1"))
	float CannonTrainRateDegPerS = 45.0f;

	/** A trained gun IGNITES once its current aim is within this many degrees of its
	 *  firing solution — so guns fire slightly staggered and slightly imperfect while
	 *  the battery is still coming onto the bearing (the wanted "cannons take time to
	 *  lay" feel). The round leaves along the TRAINED direction, not the ideal one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Guns", meta = (ClampMin = "0.1"))
	float CannonFireAlignmentDeg = 4.0f;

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

	/** Fired whenever a ship part detaches via FractureShipPart (cosmetic hook, e.g.
	 *  a HUD "LOST: Main Mast" line). Broadcasts the part's display name. */
	UPROPERTY(BlueprintAssignable, Category = "Pharaon|Fracture")
	FPharaonPartFracturedSignature OnPartFractured;

	/** Fired when the ship drops salvage into the water (sinking payout or big-breach
	 *  cargo ejection). Cosmetic hook — the HUD event feed. */
	UPROPERTY(BlueprintAssignable, Category = "Pharaon|Salvage")
	FPharaonSalvageDroppedSignature OnSalvageDropped;

	/** Human-readable label for a fracturable part index (0 fore mast, 1 mizzen
	 *  mast, 2 main mast, 3 wheel, 4 anchor). "Part N" for anything out of range. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fracture")
	static FName GetPartDisplayName(int32 PartIndex);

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

	// --- Fracture: detach a cosmetic part as a live Box3D body ----------------

	/** Number of fracturable ship parts (fixed table: 0 fore mast, 1 mizzen mast,
	 *  2 main mast, 3 wheel, 4 anchor). */
	static constexpr int32 NumShipParts = 5;

	/** Detach ship part PartIndex: hide its cosmetic component(s) and spawn ONE
	 *  ABox3DBodyActor at the part's world transform carrying the part's mesh and a
	 *  box collision shape (wood floats via a buoyancy component; the iron anchor
	 *  sinks). The spawned body gets the ship's current velocity plus ImpulseDirCmS
	 *  (a deterministic outward+up kick, cm/s). Idempotent: a part already fractured
	 *  is a no-op. Spawns a persistent world actor (not pooled). Safe post-step
	 *  (event dispatch): it only hides components and spawns actors. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fracture")
	void FractureShipPart(int32 PartIndex, const FVector& ImpulseDirCmS);

	/** True once part PartIndex has detached. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fracture")
	bool IsPartFractured(int32 PartIndex) const
	{
		return PartFractured.IsValidIndex(PartIndex) && PartFractured[PartIndex];
	}

	/** The detached body actor for PartIndex, or null if that part is still intact. */
	ABox3DBodyActor* GetFracturedPartActor(int32 PartIndex) const
	{
		return FracturedPartActors.IsValidIndex(PartIndex) ? FracturedPartActors[PartIndex].Get() : nullptr;
	}

	/** How many parts have detached so far. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fracture")
	int32 GetFracturedPartCount() const;

	// --- Deck parts (wheel/anchor): direct-hit-only, detach on a hinge -------

	/** Deck-part index (3 wheel, 4 anchor) whose world-space box (its fracture half
	 *  extents + DeckPartHitPaddingCm) contains the BODY-LOCAL point (cm) and which is
	 *  still attached, else INDEX_NONE. Wheel + anchor are OFF the damage ladder — they
	 *  shed only on a direct hit, so the hull hit handler uses this to tell a direct
	 *  strike on the wheel/anchor from a plain hull strike. */
	int32 DeckPartIndexAtLocalPoint(const FVector& BodyLocalPointCm) const;

	/** Detach deck part PartIndex (3 wheel / 4 anchor) as a live Box3D body pinned to
	 *  the ship by a revolute joint at its mount, so it dangles on the deck edge. A
	 *  second direct hit — or DeckPartDangleSeconds of sim time — breaks the joint and
	 *  it falls free. Mirrors the sail detach. Idempotent; ImpactNormal biases the
	 *  initial swing. Safe post-step (event dispatch). */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fracture")
	void DetachDeckPart(int32 PartIndex, const FVector& ImpactNormal);

	// --- Sails: direct-hit-only, detach on a pivot ---------------------------

	/** Independently-detachable sails: 0 fore, 1 main, 2 mizzen (mast-mesh order). */
	static constexpr int32 NumSails = 3;

	/** Sail index (0 fore, 1 main, 2 mizzen) whose thin collision box contains the
	 *  BODY-LOCAL point (cm) and which is still attached, else INDEX_NONE. Pure
	 *  deterministic geometry — the hull hit handler uses it to tell a cloth strike
	 *  from a hull strike. */
	int32 SailIndexAtLocalPoint(const FVector& BodyLocalPointCm) const;

	/** Detach sail SailIndex as a live Box3D body pinned to the ship by a revolute
	 *  joint at its yard (top-centre), the hinge axis athwartships so it swings
	 *  fore-aft like a flag off its halyard. A second direct hit to the dangling
	 *  sail body cuts the joint (see UPharaonSailHinge). Idempotent; ImpactNormal
	 *  biases the initial swing. Safe post-step (event dispatch). */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fracture")
	void DetachSail(int32 SailIndex, const FVector& ImpactNormal);

	/** True once sail SailIndex has been struck off onto its pivot. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fracture")
	bool IsSailDetached(int32 SailIndex) const { return SailDetached.IsValidIndex(SailIndex) && SailDetached[SailIndex]; }

	/** The detached body actor for a sail, or null while it is still bent on. */
	ABox3DBodyActor* GetDetachedSailActor(int32 SailIndex) const
	{
		return DetachedSailActors.IsValidIndex(SailIndex) ? DetachedSailActors[SailIndex].Get() : nullptr;
	}

	/** Body->OnBox3DHit listener (public so automation can drive a synthetic hit):
	 *  intercept a direct SAIL strike first (detach the sail, no hull breach),
	 *  otherwise derive the breach tier, punch the flood hole, throw debris, book
	 *  damage, broadcast OnHullBreached, and run the enemy chunk hook. Runs
	 *  post-step (event dispatch) — safe for AddBreach/SpawnBurst/spawns. */
	UFUNCTION()
	void HandleHullHit(AActor* OtherActor, FVector ImpactPoint, FVector ImpactNormal, float ApproachSpeedCmS);

protected:
	virtual void BeginPlay() override;

	/** Hook run after a hull hit is fully processed (breach + debris + damage
	 *  booked). Base: no-op. APharaonEnemyShip overrides it to accumulate hits per
	 *  flooding compartment and blow fractured hull chunks off. BodyLocalPointCm is
	 *  the impact in body-local cm; runs post-step (event dispatch). */
	virtual void OnHullHitProcessed(const FVector& ImpactPoint, const FVector& BodyLocalPointCm,
		const FVector& ImpactNormal, int32 Tier, const FVector& ImpactorVelCmS, AActor* ImpactActor) {}

	/** Spawn one salvage cask at WorldLoc with InitialVelCmS, target-locked to the
	 *  first ship that is not this one (so a sinking/breached foe's casks feed the
	 *  player). Deterministic; returns the cask or null. Protected so the enemy
	 *  man-o'-war can eject cargo on a big breach. */
	APharaonSalvage* SpawnSalvageCask(const FVector& WorldLoc, const FVector& InitialVelCmS);

private:
	UBox3DWorldSubsystem* GetSubsystem() const;
	void ApplyHullDimensions();
	/** Show ShipMeshOverride on HullMesh (loaded, oriented) and hide the cubes,
	 *  or show the placeholder cubes when no override is set. */
	void ApplyShipMesh();
	/** Load + place the cosmetic ship parts (masts/sails/wheel/anchor); hide any
	 *  whose art is absent (CI). Never in the CDO ctor. */
	void ApplyShipParts();
	/** Advance the deterministic damage-driven fracture pipeline: fracture the next
	 *  intact part in table order for each newly crossed damage multiple. */
	void UpdateDamageFractures();
	/** Fracture the next intact part (bMastsOnly restricts to parts 0..2); returns
	 *  the part index fractured, or INDEX_NONE if none remain. BreachDir biases the
	 *  outward kick (zero => use the part's own outward-from-centre direction). */
	int32 FractureNextIntactPart(bool bMastsOnly, const FVector& BreachDir);
	/** Deterministic outward+up kick velocity (cm/s) for a part, biased by BreachDir. */
	FVector ComputePartKick(int32 PartIndex, const FVector& BreachDir) const;
	/** The cosmetic component(s) of a part (primary first), for hide + transform. */
	void GetPartComponents(int32 PartIndex, TArray<UStaticMeshComponent*>& OutComps) const;
	/** Per-part config: soft mesh path, wood/iron flag, collision half extent. */
	TSoftObjectPtr<UStaticMesh> GetPartBodyMesh(int32 PartIndex) const;
	bool IsPartWood(int32 PartIndex) const;
	FVector GetPartHalfExtent(int32 PartIndex) const;
	/** Body-local mount centre (cm) of a fracturable part, from its placement offset. */
	FVector GetPartMountLocal(int32 PartIndex) const;
	/** Spawn the detached body for a part (mesh + box shape + buoyancy for wood),
	 *  carrying the ship velocity plus ImpulseDirCmS. bHitEvents opts the collision
	 *  box into hit/contact events (for the dangling second-hit break). Shared by
	 *  FractureShipPart (free-flying) and DetachDeckPart (hinged). No bookkeeping. */
	ABox3DBodyActor* SpawnDetachedPartBody(int32 PartIndex, const FVector& ImpulseDirCmS, bool bHitEvents);
	/** Pin a detached part body to the ship with a revolute joint whose frame origin is
	 *  PivotWorld and hinge axis is athwartships, register a second-hit break listener,
	 *  and schedule a sim-clock auto-break after DeckPartDangleSeconds. */
	void PinPartToShipWithHinge(ABox3DBodyActor* Part, const FVector& PivotWorld);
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

	/** Recompute the wheel/anchor mount offsets from the current hull geometry so the
	 *  deck parts sit ON the deck/hull (not floating). Called from the constructor;
	 *  the offsets stay EditAnywhere afterward. */
	void CalibrateDeckPartLayout();

	/** Slot index into the per-gun trained-aim arrays for (Side, GunIndex): port guns
	 *  [0..N), starboard guns [N..2N) — matching RebuildCannonVisuals' order. */
	int32 GunSlot(int32 Side, int32 GunIndex) const;

	/** Advance the aimed battery on the fixed sim clock: for each side with a pending
	 *  designation, slew each gun toward its ballistic solution and ignite the aligned,
	 *  loaded guns along their TRAINED direction. Deterministic. Called from UpdateSail. */
	void UpdateCannonTraining(float DeltaSeconds);

	/** Fire ONE gun (Side, GunIndex) along MuzzleDirWorld: spawn a round at rest-relative
	 *  muzzle speed (no ship-velocity inherit, like all aimed fire) and recoil the hull.
	 *  Consumes one ammo. Returns true iff a round left. */
	bool FireOneGun(int32 Side, int32 GunIndex, const FVector& MuzzleDirWorld);

	/** Rotate the cosmetic deck-gun meshes to their current trained aim (cosmetic; reads
	 *  the sim-advanced trained state, never writes it). Called from Tick. */
	void UpdateCannonAiming();

	// Sail helpers. Body-local centre of a sail's proxy (mast base + sail offset),
	// and the sail's cosmetic/collision components (0 fore, 1 main, 2 mizzen).
	FVector GetSailShapeCenterLocal(int32 SailIndex) const;
	UStaticMeshComponent* GetSailMeshComponent(int32 SailIndex) const;
	UBox3DBoxShapeComponent* GetSailShapeComponent(int32 SailIndex) const;
	TSoftObjectPtr<UStaticMesh> GetSailMeshOverride(int32 SailIndex) const;

	/** Spawn a cosmetic floating damage number at WorldPoint reading DamageInt, sized
	 *  by breach tier, keeping at most MaxDamageNumbers alive (oldest destroyed first).
	 *  Always available (engine text font); own + enemy hits both show one. */
	void SpawnDamageNumber(const FVector& WorldPoint, int32 Tier, int32 DamageInt);

	/** Bound to Flooding->OnSinkingStateChanged: a ship that starts sinking pays out a
	 *  deterministic ring of salvage casks (once). */
	UFUNCTION()
	void HandleSinkingStateChanged(bool bSinking);

	/** Live damage numbers spawned by this hull, tracked so the count stays capped. */
	TArray<TWeakObjectPtr<APharaonDamageNumber>> LiveDamageNumbers;

	/** Cap on simultaneously-live damage numbers (keeps the screen clean). */
	static constexpr int32 MaxDamageNumbers = 8;

	/** Number of salvage casks a sinking ship pays out. */
	static constexpr int32 SinkingSalvageCasks = 3;

	/** One-shot latch so the sinking payout fires once even if the state toggles. */
	bool bPaidSinkingSalvage = false;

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

	// Fracture state. PartFractured[i]/FracturedPartActors[i] are sized NumShipParts
	// at BeginPlay. DamageFracturesTriggered is how many damage multiples have been
	// consumed (so re-crossing an already-passed threshold never re-fractures).
	TArray<bool> PartFractured;
	TArray<TWeakObjectPtr<ABox3DBodyActor>> FracturedPartActors;
	int32 DamageFracturesTriggered = 0;

	// Sail detach state, sized NumSails at BeginPlay. SailHinges keeps the per-sail
	// "second hit frees it" listeners alive (bound to each dangling sail body).
	TArray<bool> SailDetached;
	TArray<TWeakObjectPtr<ABox3DBodyActor>> DetachedSailActors;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPharaonSailHinge>> SailHinges;

	// Dangling deck-part (wheel/anchor) hinge listeners, kept alive like SailHinges.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPharaonSailHinge>> DeckPartHinges;

	// Sim-clock auto-break countdowns for dangling deck-part joints: each joint's
	// revolute pin is destroyed once its timer runs out (or a 2nd hit frees it first).
	struct FDanglingJointBreak
	{
		TWeakObjectPtr<UBox3DRevoluteJointComponent> Joint;
		float SecondsRemaining = 0.0f;
	};
	TArray<FDanglingJointBreak> DanglingJointBreaks;

	// Cosmetic deck-gun meshes, rebuilt by RebuildCannonVisuals.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> CannonVisuals;

	// --- Aimed battery (designate-train-fire) state, per side (index 0 = port /
	//     Side -1, index 1 = starboard / Side +1). Advanced on the fixed sim clock. ---
	FVector PendingTarget[2] = { FVector::ZeroVector, FVector::ZeroVector };
	bool bHasPendingTarget[2] = { false, false };
	// Per-gun trained aim (body-local unit dir) and per-volley fired latch, sized
	// 2 * NumGunsPerSide at BeginPlay; slot = GunSlot(Side, GunIndex).
	TArray<FVector> TrainedDirLocal;
	TArray<bool> GunFiredThisVolley;
};
