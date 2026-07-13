// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PharaonShipPawn.h"
#include "PharaonEnemyShip.generated.h"

class UGeometryCollection;
class UGeometryCollectionComponent;
class UPharaonHullFragmentPoolComponent;
class UPharaonHullArmorComponent;

/** Pure selection input for one renderable Geometry Collection leaf. Bounds are
 *  expressed in world centimetres so the selector is independent of GC scale. */
struct FPharaonHullLeafCandidate
{
	int32 TransformIndex = INDEX_NONE;
	FVector WorldCentroid = FVector::ZeroVector;
	FVector SizeCm = FVector::ZeroVector;
	bool bEligible = false;
};

/**
 * "Operation Pharaon" hostile man-o'-war — a Box3D-driven galleon that fights
 * back. It is a plain APharaonShipPawn subclass (same emergent hull, buoyancy,
 * flooding, breach and broadside plumbing), plus a deliberately DUMB, fully
 * DETERMINISTIC AI:
 *
 *   1. Sail toward WaypointWorld (arcade helm): hold cruise sail and steer the
 *      rudder proportionally toward the bearing to the waypoint.
 *   2. When TargetActor lies abeam (near the beam, |cos(angle to bow)| within
 *      AbeamCosTolerance) AND within EngagementRangeCm, fire the broadside on the
 *      side the target is on. FireBroadside self-gates on reload/ammo, so it is
 *      safe to request every step.
 *
 * ALL of this runs inside UpdateSail — the ship's fixed-step entry point that
 * automation drives directly and Tick calls once per frame — NOT a separate Tick
 * path, and it uses only the fixed DeltaSeconds and sim-derived pose (no engine
 * wall-clock, no unseeded randomness), so a replay is bit-identical.
 *
 * With neither a waypoint (bHasWaypoint == false) nor a TargetActor the AI is
 * inert: the hull just floats and station-keeps — the state the sink test shoots
 * at.
 */
UCLASS()
class BOX3DDEMOS_API APharaonEnemyShip : public APharaonShipPawn
{
	GENERATED_BODY()

public:
	APharaonEnemyShip();

	/** DEV: blow K hull chunks off near the bow — driven by the console command
	 *  `Pharaon.BlowEnemyChunks [K]` (registered in the cpp). Manual visual
	 *  verification of the GC chunk release without needing gunnery. */
	void DebugBlowChunks(int32 K);

	/** World point (cm) the AI steers toward when bHasWaypoint is true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI")
	FVector WaypointWorld = FVector::ZeroVector;

	/** Whether the AI has a waypoint to sail to (false = hold station). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI")
	bool bHasWaypoint = false;

	/** The vessel to engage — usually the player's Monte Cristo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI")
	TObjectPtr<AActor> TargetActor;

	/** Max horizontal range (cm) at which the AI will open fire. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI", meta = (ClampMin = "0"))
	float EngagementRangeCm = 12000.0f;

	/** Cruise sail setting [0,1] the AI holds while it has a waypoint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI", meta = (ClampMin = "0", ClampMax = "1"))
	float AICruiseSail = 1.0f;

	/** Proportional rudder gain applied to the (signed) bearing error toward the
	 *  waypoint — how hard the helm chases the heading. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI", meta = (ClampMin = "0"))
	float AITurnGain = 2.5f;

	/** How "abeam" the target must be to fire: fire only when the absolute cosine
	 *  of the angle between the bow and the bearing-to-target is <= this (0 = dead
	 *  abeam only, 1 = any bearing). 0.5 ~= within 60 deg of the beam. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|AI", meta = (ClampMin = "0", ClampMax = "1"))
	float AbeamCosTolerance = 0.5f;

	/** Runs the AI (steer + fire) then the base sail/rudder physics, all on the
	 *  fixed-step clock. */
	virtual void UpdateSail(float DeltaSeconds) override;

	/** Which broadside the AI would fire at TargetActor right now: +1 starboard,
	 *  -1 port, 0 if it would not fire (no/!valid target, out of range, or not
	 *  abeam). Pure query — a HUD/test hook, no side effects. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|AI")
	int32 GetEngagementSide() const;

	// --- Fractured hull (Geometry Collection) + Box3D chunk blow-off ----------

	/** The showcase fractured-hull Geometry Collection. Mounted RENDER-ONLY
	 *  (Chaos does not simulate it — SetSimulatePhysics(false)) and anchored to the
	 *  Box3D body, which stays the ONLY thing that moves the ship. Soft + pack-gated:
	 *  where the pack is absent (CI/HostProject) this stays null and the static
	 *  HullMesh path is kept, so every existing test still runs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture")
	TSoftObjectPtr<UGeometryCollection> FracturedHullGC;

	/** Opt-in legacy fractured-hull presentation. Modular Box3D armor is the
	 *  production path; this compatibility mode also mounts/releases GC leaves. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture")
	bool bUseGeometryCollectionFractureCompatibility = false;

	/** Fallback switch: if a per-chunk hide were NOT available we would release
	 *  chunks via a Chaos strain/field (cosmetic-only, no Box3D interaction). It is
	 *  NOT needed — UE 5.8 exposes SetLocalRestTransforms, so the preferred path
	 *  (hide the actual fractured pieces + burst Box3D debris) is used. Left as a
	 *  documented, default-off escape hatch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture")
	bool bChaosChunkRelease = false;

	/** How many chunk-release EVENTS have fired (one per compartment that reached
	 *  its blow-off trigger). Deterministic bookkeeping — a HUD/QA/test hook. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fracture")
	int32 GetChunkReleaseCount() const { return ChunkReleaseCount; }

	/** Accumulated cannonball hits booked against flooding compartment Comp so far. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fracture")
	int32 GetCompartmentHitCount(int32 Comp) const;

	/** Total GC chunks hidden (blown off) so far. 0 without the GC asset. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Fracture")
	int32 GetHiddenChunkCount() const { return HiddenChunks.Num(); }

	/** Direct cannon hits visibly release 2/3/4 leaves for damage tiers 1/2/3. */
	static int32 GetDirectHitFragmentCount(int32 Tier)
	{
		return 1 + FMath::Clamp(Tier, 1, 3);
	}

	/** Deterministically choose bounded leaves without touching the GC. Excludes
	 *  ineligible, tiny and oversized geometry, then accepts nearest leaves while
	 *  the cumulative largest-face area remains inside MaxTotalAreaCm2. */
	static TArray<int32> SelectHullLeafCandidates(
		const TArray<FPharaonHullLeafCandidate>& Candidates,
		const FVector& WorldImpact, int32 MaxCount,
		float MinLongestDimensionCm, float MaxLongestDimensionCm,
		float MaxTotalAreaCm2);

	/** Smallest longest-axis size accepted as a visible hull fragment. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture|Selection", meta = (ClampMin = "0"))
	float MinHullChunkDimensionCm = 10.0f;

	/** Largest longest-axis size a single hit may remove. Prevents a broad hull
	 *  section from disappearing because its GC leaf happened to be nearest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture|Selection", meta = (ClampMin = "1"))
	float MaxHullChunkDimensionCm = 800.0f;

	/** Maximum sum of each selected leaf's largest face area per hit (cm^2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pharaon|Fracture|Selection", meta = (ClampMin = "1"))
	float MaxHullChunkAreaPerHitCm2 = 300000.0f;

	/** Exact-leaf Box3D fragment pool. The source GC is hidden only when this pool
	 *  successfully activates the corresponding leaf visual. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture")
	TObjectPtr<UPharaonHullFragmentPoolComponent> HullFragmentPool;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pharaon|Armor")
	TObjectPtr<UPharaonHullArmorComponent> HullArmor;

	/** Number of modular armor panels released from the hull so far. */
	UFUNCTION(BlueprintCallable, Category = "Pharaon|Armor")
	int32 GetDetachedArmorPanelCount() const;

protected:
	virtual void BeginPlay() override;

	/** Cannonball hits damage modular armor. When legacy GC compatibility is
	 *  enabled, also retains its per-compartment chunk-release behavior.
	 *  Breach/flood/damage were already booked by the base HandleHullHit. */
	virtual void OnHullHitProcessed(const FVector& ImpactPoint, const FVector& BodyLocalPointCm,
		const FVector& ImpactNormal, int32 Tier, const FVector& ImpactorVelCmS, AActor* ImpactActor) override;

private:
	/** Set SailSetting / RudderInput to chase WaypointWorld (no-op when the AI has
	 *  no waypoint, leaving the hull to station-keep). */
	void RunAISteering();

	/** Resolve the soft GC (pack-gated) and, if present, hide the static HullMesh
	 *  and mount a render-only kinematic UGeometryCollectionComponent on the Box3D
	 *  body using the same MeshRelativeRotation/Location as HullMesh. */
	void ApplyFracturedHullGC();

	/** Release the K nearest hull chunks to WorldImpact: (preferred) hide those GC
	 *  chunk transforms so the hull loses its actual fractured pieces, AND burst K
	 *  Box3D HeavyDebris at the chunk centroids inheriting ImpactorVelCmS so the
	 *  flying pieces splash/float like all wreckage. Without the GC asset it just
	 *  bursts K debris at the impact (the headless-testable path). */
	void ReleaseHullChunksNear(const FVector& WorldImpact, const FVector& ImpactNormal,
		int32 Tier, int32 K, const FVector& ImpactorVelCmS);

	/** Mounted render-only fractured hull; null without the pack. */
	UPROPERTY(Transient)
	TObjectPtr<UGeometryCollectionComponent> HullGCComp;

	/** Per-compartment cannonball-hit tally and one-shot "already blew chunks" latch
	 *  (keyed by flooding compartment index; -1 buckets pre-bounds hits). */
	TMap<int32, int32> CompartmentHitCount;
	TSet<int32> ReleasedCompartments;

	/** GC transform indices already hidden (blown off), so we never re-hide one. */
	TSet<int32> HiddenChunks;

	int32 ChunkReleaseCount = 0;
};
