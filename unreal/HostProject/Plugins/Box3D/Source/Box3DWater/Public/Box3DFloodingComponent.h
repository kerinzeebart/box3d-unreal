// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Box3DFloodingComponent.generated.h"

class UBox3DBodyComponent;
class UBox3DBuoyancyComponent;
class UBox3DWorldSubsystem;

/**
 * A single hull breach: a hole of a given area at a body-local point that
 * ingests water (Torricelli) into the compartment it belongs to until plugged.
 */
USTRUCT(BlueprintType)
struct FBox3DHullBreach
{
	GENERATED_BODY()

	/** Where the hole is, in body-local space (cm). */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D|Flooding")
	FVector LocalPoint = FVector::ZeroVector;

	/** Effective hole area for the Torricelli discharge (cm^2). */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D|Flooding")
	float HoleAreaCm2 = 0.0f;

	/** Index of the compartment this hole feeds. -1 until the body bounds are
	 *  known (assigned lazily at init). */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D|Flooding")
	int32 Compartment = -1;

	/** True once the crew has plugged this hole: it stops ingesting. */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D|Flooding")
	bool bPlugged = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FBox3DFloodSignature, int32, Compartment, float, Fill);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FBox3DSinkSignature, bool, bSinking);

/**
 * Deterministic compartment flooding for a Box3D ship hull. Attach to an actor
 * that also carries a UBox3DBodyComponent and a UBox3DBuoyancyComponent.
 *
 * The hull's shape bounds are divided into a CompartmentGrid (length x beam)
 * grid of compartments. Each fixed simulation step (via the subsystem's
 * OnPreStep hook, all in doubles on the deterministic sim clock — never engine
 * time) the component:
 *   1. Ingests water through every unplugged breach at the Torricelli rate
 *      Q = Cd * A * sqrt(2 g h), where h is the head of water above the hole
 *      taken from the SIBLING buoyancy component's water surface (so flooding
 *      and flotation see one surface). Holes above the surface ingest nothing.
 *   2. Drains PumpRateLitersPerS (total, split across currently-flooding
 *      compartments) and clamps each compartment fill to [0, capacity].
 *   3. Applies the flood-water weight (m_w * g, down) at each flooding
 *      compartment's centroid, biased FreeSurfaceBias of the compartment
 *      half-width toward the current low side (the free-surface effect that
 *      makes a listing ship list harder), via b3Body_ApplyForce.
 *   4. Feeds the buoyancy component a per-sample volume scale of
 *      1 - FillFraction(compartment) so displaced volume is lost where the hull
 *      is flooded. Between the lost buoyancy and the added weight the ship
 *      sinks emergently when breached badly enough.
 *
 * All UE<->Box3D conversion goes through Box3DMath.h.
 */
UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DWATER_API UBox3DFloodingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UBox3DFloodingComponent();

	/** Compartment grid over the hull shape bounds: X = length divisions, Y = beam divisions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Flooding")
	FIntPoint CompartmentGrid = FIntPoint(3, 2);

	/** Torricelli discharge coefficient Cd (dimensionless, ~0.6 for a sharp orifice). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Flooding", meta = (ClampMin = "0"))
	float DischargeCoefficient = 0.6f;

	/** Total bilge-pump capacity in liters/second, split across the currently-flooding compartments. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Flooding", meta = (ClampMin = "0"))
	float PumpRateLitersPerS = 20.0f;

	/** 0..1: how far (as a fraction of the compartment half-width) the water CG
	 *  shifts toward the low side. Models the destabilising free-surface effect. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Flooding", meta = (ClampMin = "0", ClampMax = "1"))
	float FreeSurfaceBias = 0.35f;

	/** Override the hull bounds (body-local cm) the compartment grid + flood capacity
	 *  are built from, instead of the union of the body's collision shapes. Set a
	 *  NON-zero half extent to pin flooding to the ACTUAL hull so decorative or
	 *  above-deck shapes (e.g. sail collision proxies) don't inflate the flooded
	 *  volume; zero (default) keeps the shape-derived bounds. Must be set before the
	 *  first simulation step (bounds derive once, on first pre-step with a valid
	 *  body). No-op afterwards. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Flooding")
	void SetHullBoundsOverride(FVector CenterCm, FVector HalfExtentCm);

	/** Punch a hole at a body-local point (cm) with the given area (cm^2). Returns
	 *  the breach id (index) or -1 if the input is degenerate. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Flooding")
	int32 AddBreach(FVector BodyLocalPointCm, float HoleAreaCm2);

	/** Plug a breach so it stops ingesting. Returns false for an invalid id. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Flooding")
	bool PlugBreach(int32 BreachId);

	/** Current fill fraction [0,1] of a compartment (0 for an out-of-range index). */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Flooding")
	float GetCompartmentFill(int32 Compartment) const;

	/** Total flooded water volume across all compartments, in liters. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Flooding")
	float GetTotalFloodedLiters() const;

	/** Total flood capacity across every compartment, in liters (the hull's full
	 *  interior volume). Read-only; 0 until the component initialises on its first
	 *  pre-step with a valid body. HALF this is the sinking threshold that trips
	 *  OnSinkingStateChanged, so a HUD flood gauge scales its fill against it. */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Flooding")
	float GetTotalCapacityLiters() const;

	/** Public read-only wrapper over the private compartment mapping: the index of
	 *  the compartment a body-local point (cm) falls in (X = length division, Y =
	 *  beam division, packed Ix*GridY+Iy), or -1 until the hull bounds are derived
	 *  (first pre-step with a valid body). Const, no side effects — hull-hit code
	 *  buckets damage per compartment through this. Out-of-bounds points clamp to
	 *  the nearest edge compartment (never -1 once bounds are known). */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Flooding")
	int32 GetCompartmentForLocalPoint(FVector BodyLocalPointCm) const { return CompartmentForLocalPoint(BodyLocalPointCm); }

	// --- Editor visualization read access ------------------------------------
	// Read-only const accessors consumed by the Box3DEditor component visualizer
	// (FBox3DFloodingVisualizer) to draw compartments, breaches and the water
	// line. Bounds are the zero vector until the component initialises on its
	// first pre-step with a valid body; callers must treat a zero BoundsSizeCm
	// as "not yet available" and draw nothing.

	/** Authored breaches (body-local points, area, compartment, plugged state). */
	const TArray<FBox3DHullBreach>& GetBreaches() const { return Breaches; }

	/** Hull bounds lower corner in body-local space (cm). Zero until initialised. */
	FVector GetBoundsMinCm() const { return BoundsMinCm; }

	/** Hull bounds size in body-local space (cm). Zero until initialised. */
	FVector GetBoundsSizeCm() const { return BoundsSizeCm; }

	/** Fired when a compartment's fill fraction changes appreciably. */
	UPROPERTY(BlueprintAssignable, Category = "Box3D|Flooding")
	FBox3DFloodSignature OnCompartmentFloodingChanged;

	/** Fired when the total flood volume crosses 0.5 of total capacity. */
	UPROPERTY(BlueprintAssignable, Category = "Box3D|Flooding")
	FBox3DSinkSignature OnSinkingStateChanged;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Resolve siblings + subsystem and (once the body exists) derive the hull
	 *  bounds, compartment layout and per-compartment capacity, then register the
	 *  buoyancy volume-scale provider. Returns true once armed and non-degenerate. */
	bool EnsureInitialized();

	/** OnPreStep listener: ingest, pump, apply water weight for the step to come. */
	void HandlePreStep(UBox3DWorldSubsystem& Subsystem, int64 StepIndex);

	/** Compartment index for a body-local point (cm), or -1 if bounds unknown. */
	int32 CompartmentForLocalPoint(const FVector& LocalPointCm) const;

	/** Total number of compartments = CompartmentGrid.X * CompartmentGrid.Y (>=1). */
	int32 NumCompartments() const;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DBodyComponent> Body;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DBuoyancyComponent> Buoyancy;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DWorldSubsystem> Subsystem;

	FDelegateHandle PreStepHandle;

	/** Authored breaches. Index is the breach id returned by AddBreach. */
	TArray<FBox3DHullBreach> Breaches;

	/** Per-compartment filled water volume, cm^3 (parallel to compartment index). */
	TArray<double> CompartmentFillCm3;

	/** Last broadcast fill fraction per compartment (for change detection). */
	TArray<double> LastBroadcastFraction;

	// Hull bounds in body-local space (cm), derived at first-valid-body init.
	FVector BoundsMinCm = FVector::ZeroVector;
	FVector BoundsSizeCm = FVector::ZeroVector;

	// Optional explicit hull-bounds override (body-local cm). When bHasBoundsOverride
	// is set, EnsureInitialized uses these instead of the shape-union AABB, so
	// above-deck shapes never inflate the flooded volume.
	FVector BoundsOverrideCenterCm = FVector::ZeroVector;
	FVector BoundsOverrideHalfExtentCm = FVector::ZeroVector;
	bool bHasBoundsOverride = false;
	double CompartmentCapacityCm3 = 0.0; // per compartment (equal share of hull volume)
	double GravityAccelMS2 = 9.81;

	bool bInitialized = false;
	bool bDegenerate = false;
	bool bSinking = false;
	/** One-shot sample/compartment coverage warning latch (see HandlePreStep). */
	bool bCoverageChecked = false;
};
